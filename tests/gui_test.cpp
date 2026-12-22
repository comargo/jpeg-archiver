// Tests of the GUI: ProcessLogModel and MainDialog driven through its widgets.
// Run on Qt's offscreen platform. Messages the dialog would show in a modal
// box are collected by a subclass.
#include "jpeg_test_utils.h"

#include <maindialog.h>
#include <pathconv.h>
#include <processlogmodel.h>

#include <gtest/gtest.h>

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace batch = jpeg_archiver::batch;

namespace {

bool waitUntil(const std::function<bool()> &condition, int timeoutMs = 30000)
{
    for (int waited = 0; waited < timeoutMs; waited += 5) {
        QCoreApplication::processEvents();
        if (condition())
            return true;
        QThread::msleep(5);
    }
    return condition();
}

// Holds a scan on its worker thread until released, until the scan's stop is
// requested (`stopSeen` tells which), or until a timeout, so that a broken
// implementation fails instead of hanging.
class ScanGate
{
public:
    static constexpr auto timeout = std::chrono::seconds(10);
    std::atomic<bool> entered = false;
    std::atomic<bool> stopSeen = false;

    void wait(const std::stop_token &stop)
    {
        entered = true;
        std::unique_lock lock(m_mutex);
        m_cv.wait_for(lock, stop, timeout, [this] { return m_released; });
        stopSeen = stop.stop_requested();
    }
    void release()
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_released = true;
        }
        m_cv.notify_all();
    }

private:
    std::mutex m_mutex;
    std::condition_variable_any m_cv;
    bool m_released = false;
};

// Holds files on their worker threads: each wait() takes a permit, or
// passes once the gate is open (or after a timeout, so that a broken
// implementation fails instead of hanging).
class JobGate
{
public:
    static constexpr auto timeout = std::chrono::seconds(10);
    std::atomic<int> arrived = 0;

    void wait()
    {
        ++arrived;
        std::unique_lock lock(m_mutex);
        m_cv.wait_for(lock, timeout, [this] { return m_open || m_permits > 0; });
        if (!m_open && m_permits > 0)
            --m_permits;
    }
    void allow(int files)
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_permits += files;
        }
        m_cv.notify_all();
    }
    void open()
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_open = true;
        }
        m_cv.notify_all();
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_cv;
    int m_permits = 0;
    bool m_open = false;
};

// Counts on which thread pool the hooks run.
struct PoolCheck
{
    std::atomic<int> onGlobal = 0;
    std::atomic<int> onWorker = 0;

    void record()
    {
        if (QThreadPool::globalInstance()->contains(QThread::currentThread()))
            ++onGlobal;
        if (MainDialog::workerPool()->contains(QThread::currentThread()))
            ++onWorker;
    }
};

class TestDialog : public MainDialog
{
public:
    QStringList messages;
    bool interrupt = true;
    int confirmCalls = 0;
    bool finishWhileAsking = false;
    bool processingOnEntry = false; // isRunning() when the box opened
    bool processingOnReturn = true; // isRunning() when it closed
    int runsFinished = 0;
    std::shared_ptr<ScanGate> gate;       // set: every scan waits for it
    std::shared_ptr<JobGate> jobGate;     // set: every file waits for it
    std::shared_ptr<PoolCheck> poolCheck; // set: the hooks record their pool
    std::function<void()> whileAsking;    // runs inside the confirmation

    TestDialog()
    {
        connect(this, &MainDialog::runFinished, this, [this] { ++runsFinished; });
    }

protected:
    std::function<void(const std::stop_token &)> scanHook() const override
    {
        if (!gate && !poolCheck)
            return {};
        return [g = gate, p = poolCheck](const std::stop_token &stop) {
            if (p)
                p->record();
            if (g)
                g->wait(stop);
        };
    }
    std::function<void()> jobHook() const override
    {
        if (!jobGate && !poolCheck)
            return {};
        return [g = jobGate, p = poolCheck] {
            if (p)
                p->record();
            if (g)
                g->wait();
        };
    }
    void showMessage(const QString &text) override { messages << text; }
    bool confirmInterrupt() override
    {
        ++confirmCalls;
        processingOnEntry = isRunning();
        if (whileAsking)
            whileAsking();
        if (finishWhileAsking)
            waitUntil([this] { return !isRunning(); });
        processingOnReturn = isRunning();
        return interrupt;
    }
};

class GuiTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        QSettings().clear();
        ASSERT_TRUE(dir.isValid());
        root = toPath(dir.path());
    }

    fs::path makeJpeg(const fs::path &path, int size = 128, std::uint32_t seed = 1)
    {
        fs::create_directories(path.parent_path());
        testutil::writeFile(
            path, testutil::encodeJpeg(
                      testutil::makeImage(testutil::Pattern::Blurred, size, size, seed), 95));
        return path;
    }

    template<class W>
    W *child(QDialog &d, const char *name)
    {
        W *w = d.findChild<W *>(name);
        EXPECT_NE(w, nullptr) << name;
        return w;
    }

    void fill(TestDialog &d, const fs::path &in, const fs::path &out, bool overwrite = false)
    {
        child<QLineEdit>(d, "inputLineEdit")->setText(toQString(in));
        child<QLineEdit>(d, "outputLineEdit")->setText(toQString(out));
        child<QCheckBox>(d, "overwriteCheckBox")->setChecked(overwrite);
    }

    void start(TestDialog &d)
    {
        child<QDialogButtonBox>(d, "buttonBox")->button(QDialogButtonBox::Ok)->click();
    }

    QPushButton *okButton(TestDialog &d)
    {
        return child<QDialogButtonBox>(d, "buttonBox")->button(QDialogButtonBox::Ok);
    }

    QPushButton *stopButton(TestDialog &d) { return child<QPushButton>(d, "stopButton"); }

    void stop(TestDialog &d) { stopButton(d)->click(); }

    // The controls as they are between runs: Ok in place of Stop.
    void expectIdleControls(TestDialog &d)
    {
        EXPECT_TRUE(okButton(d)->isVisible());
        EXPECT_TRUE(okButton(d)->isEnabled());
        EXPECT_FALSE(stopButton(d)->isVisible());
        EXPECT_TRUE(child<QLineEdit>(d, "inputLineEdit")->isEnabled());
        EXPECT_TRUE(child<QCheckBox>(d, "overwriteCheckBox")->isEnabled());
    }

    QString progressFormat(TestDialog &d)
    {
        return child<QProgressBar>(d, "progressBar")->format();
    }

    void makeJpegs(const fs::path &dir, int count, int size)
    {
        for (int i = 0; i < count; ++i)
            makeJpeg(dir / std::format("p{:04}.jpg", i), size, static_cast<std::uint32_t>(i));
    }

    static std::size_t filesIn(const fs::path &dir)
    {
        std::size_t n = 0;
        if (fs::exists(dir))
            for (const auto &e : fs::recursive_directory_iterator(dir))
                n += e.is_regular_file();
        return n;
    }

    void run(TestDialog &d)
    {
        start(d);
        ASSERT_TRUE(waitUntil([&] { return !d.isRunning(); }));
    }

    // Starts a run and calls `action` from processingStarted: the scan is
    // over and no result has been delivered yet.
    void whenProcessingStarts(TestDialog &d, const std::function<void()> &action)
    {
        bool called = false;
        const auto c = QObject::connect(&d, &MainDialog::processingStarted, &d, [&] {
            called = true;
            action();
        });
        start(d);
        const bool ok = waitUntil([&] { return called; });
        QObject::disconnect(c);
        ASSERT_TRUE(ok);
    }

    // Waits for every task of the worker pool (abandoned scans included),
    // then delivers what they posted.
    static void drainWorkers()
    {
        MainDialog::workerPool()->waitForDone();
        QCoreApplication::processEvents();
    }

    ProcessLogModel *model(TestDialog &d)
    {
        return qobject_cast<ProcessLogModel *>(child<QTableView>(d, "logView")->model());
    }

    QTemporaryDir dir;
    fs::path root;
};

batch::FileReport report(
    batch::Status status, int quality, std::uintmax_t in, std::uintmax_t out,
    const std::string &message = {})
{
    batch::FileReport r;
    r.input = "a.jpg";
    r.status = status;
    r.quality = quality;
    r.inSize = in;
    r.outSize = out;
    r.message = message;
    return r;
}

} // namespace

TEST(ProcessLogModelTest, RowsComeFromReports)
{
    ProcessLogModel m;
    m.append(report(batch::Status::Recompressed, 77, 2000, 1000));
    m.append(report(batch::Status::Copied, 0, 500, 500, "no gain"));
    m.append(report(batch::Status::Failed, 0, 0, 0, "corrupt"));
    ASSERT_EQ(m.rowCount(), 3);
    auto text = [&](int row, int col) { return m.index(row, col).data().toString(); };
    EXPECT_EQ(text(0, ProcessLogModel::File), "a.jpg");
    EXPECT_EQ(text(0, ProcessLogModel::Status), "DONE");
    EXPECT_EQ(text(0, ProcessLogModel::Quality), "77");
    EXPECT_EQ(text(0, ProcessLogModel::Ratio), "50%");
    EXPECT_EQ(text(1, ProcessLogModel::Status), "COPY");
    EXPECT_FALSE(m.index(1, ProcessLogModel::Quality).data().isValid());
    EXPECT_EQ(text(1, ProcessLogModel::Message), "no gain");
    EXPECT_EQ(text(2, ProcessLogModel::Status), "ERR");
    EXPECT_EQ(text(2, ProcessLogModel::Message), "corrupt");
    EXPECT_FALSE(m.index(2, ProcessLogModel::OutSize).data().isValid());
    EXPECT_EQ(m.report(2).message, "corrupt");
    m.clear();
    EXPECT_EQ(m.rowCount(), 0);
}

// Keys sort the rows, equal keys keep insertion order, append goes last.
TEST(ProcessLogModelTest, InsertOrderedSortsByKey)
{
    ProcessLogModel m;
    auto named = [](const char *name) {
        batch::FileReport r;
        r.input = name;
        return r;
    };
    m.insertOrdered(3, named("c"));
    m.insertOrdered(1, named("a"));
    m.insertOrdered(2, named("b"));
    m.insertOrdered(2, named("b2"));
    m.insertOrdered(1, named("a2"));
    m.append(named("last"));
    const std::vector<std::string> expected{"a", "a2", "b", "b2", "c", "last"};
    ASSERT_EQ(m.rowCount(), static_cast<int>(expected.size()));
    for (int i = 0; i < m.rowCount(); ++i)
        EXPECT_EQ(m.report(i).input.string(), expected[static_cast<std::size_t>(i)]) << i;
}

// A size over 1 MiB used to show KB because the second `if` overrode the first.
TEST(ProcessLogModelTest, SizeUnits)
{
    EXPECT_EQ(ProcessLogModel::sizeToString(0), "0 bytes");
    EXPECT_EQ(ProcessLogModel::sizeToString(1023), "1023 bytes");
    EXPECT_EQ(ProcessLogModel::sizeToString(1024), "1.00 KB");
    EXPECT_EQ(ProcessLogModel::sizeToString(1536), "1.50 KB");
    EXPECT_EQ(ProcessLogModel::sizeToString(1024 * 1024 - 1), "1.00 MB");
    EXPECT_EQ(ProcessLogModel::sizeToString(1024 * 1024 - 100), "1023.90 KB");
    EXPECT_EQ(ProcessLogModel::sizeToString(std::uintmax_t{1024} * 1024), "1.00 MB");
    EXPECT_EQ(ProcessLogModel::sizeToString(5 * 1024 * 1024 + 512 * 1024), "5.50 MB");
}

// The single-file output used to be taken from the input field.
TEST_F(GuiTest, SingleFileGoesToOutputField)
{
    const fs::path in = makeJpeg(root / "in" / "photo.jpg");
    const fs::path out = root / "out" / "result.jpg";
    TestDialog d;
    fill(d, in, out);
    run(d);
    EXPECT_TRUE(d.messages.isEmpty());
    EXPECT_TRUE(fs::exists(out));
    EXPECT_TRUE(fs::exists(in));
    ASSERT_EQ(model(d)->rowCount(), 1);
    EXPECT_EQ(model(d)->report(0).status, batch::Status::Recompressed);
    EXPECT_EQ(model(d)->report(0).output, out);
    EXPECT_EQ(model(d)->index(0, ProcessLogModel::Status).data().toString(), "DONE");
}

#ifndef _WIN32
TEST(ProcessLogModelTest, MessageEncodingRoundTrips)
{
    const std::string cyrillic
        = "\xd0\xbe\xd1\x88\xd0\xb8\xd0\xb1\xd0\xba\xd0\xb0"; // "ошибка" in UTF-8
    EXPECT_EQ(messageToQString(cyrillic), QString::fromUtf8("ошибка"));
    ProcessLogModel m;
    m.append(report(batch::Status::Failed, 0, 0, 0, cyrillic));
    EXPECT_EQ(m.index(0, ProcessLogModel::Message).data().toString(), QString::fromUtf8("ошибка"));
    EXPECT_EQ(
        m.index(0, ProcessLogModel::File).data(Qt::ToolTipRole).toString(),
        QString::fromUtf8("ошибка"));
}
#endif

// Spaces pasted around a path must not end up in the file names. On Windows
// only the leading spaces are effectively tested: Win32 strips trailing ones.
TEST_F(GuiTest, SurroundingSpacesAreTrimmed)
{
    const fs::path in = makeJpeg(root / "in" / "photo.jpg");
    const fs::path out = root / "out" / "result.jpg";
    TestDialog d;
    fill(d, in, out);
    child<QLineEdit>(d, "inputLineEdit")->setText("  " + toQString(in) + " ");
    child<QLineEdit>(d, "outputLineEdit")->setText(" " + toQString(out) + "  ");
    run(d);
    EXPECT_TRUE(d.messages.isEmpty());
    EXPECT_TRUE(fs::exists(out));
    // Not fs::exists("result.jpg  "): Windows strips trailing spaces.
    std::vector<std::string> names;
    for (const auto &e : fs::directory_iterator(root / "out"))
        names.push_back(e.path().filename().string());
    EXPECT_EQ(names, std::vector<std::string>{"result.jpg"});
}

TEST_F(GuiTest, DirectoryKeepsRelativePaths)
{
    makeJpeg(root / "in" / "a.jpg", 128, 1);
    makeJpeg(root / "in" / "sub" / "b.JPEG", 128, 2);
    testutil::writeFile(root / "in" / "notes.txt", {'x'});
    TestDialog d;
    fill(d, root / "in", root / "out");
    run(d);
    EXPECT_TRUE(d.messages.isEmpty());
    EXPECT_TRUE(fs::exists(root / "out" / "a.jpg"));
    EXPECT_TRUE(fs::exists(root / "out" / "sub" / "b.JPEG"));
    EXPECT_EQ(model(d)->rowCount(), 2);
}

// Files that are not recompressed are copied, an error is logged as ERR.
TEST_F(GuiTest, FailedFileIsLoggedAndOthersGoOn)
{
    makeJpeg(root / "in" / "a.jpg");
    testutil::writeFile(root / "in" / "bad.jpg", {1, 2, 3, 4});
    TestDialog d;
    fill(d, root / "in", root / "out");
    run(d);
    ASSERT_EQ(model(d)->rowCount(), 2);
    // Rows are in scan (sorted) order: a.jpg, bad.jpg.
    EXPECT_EQ(model(d)->report(0).input.filename(), "a.jpg");
    EXPECT_NE(model(d)->report(0).status, batch::Status::Failed);
    EXPECT_EQ(model(d)->report(1).input.filename(), "bad.jpg");
    EXPECT_EQ(model(d)->report(1).status, batch::Status::Failed);
    EXPECT_TRUE(fs::exists(root / "out" / "a.jpg"));
}

// Rows come in scan order although the workers finish in any order.
TEST_F(GuiTest, RowsAreInScanOrder)
{
    if (MainDialog::workerPool()->maxThreadCount() < 2)
        GTEST_SKIP() << "needs at least two worker threads";
    const int count = 2 * MainDialog::workerPool()->maxThreadCount() + 12;
    std::vector<std::string> expected;
    for (int i = 0; i < count; ++i) {
        // Different sizes, so that the completion order differs from the name order.
        const std::string name = std::format("p{:04}.jpg", i);
        makeJpeg(root / "in" / name, i % 2 ? 64 : 320, static_cast<std::uint32_t>(i));
        expected.push_back(name);
    }
    TestDialog d;
    fill(d, root / "in", root / "out");
    run(d);
    ASSERT_EQ(model(d)->rowCount(), count);
    for (int i = 0; i < count; ++i)
        EXPECT_EQ(model(d)->report(i).input.filename().string(), expected[static_cast<std::size_t>(i)])
            << i;
}

// Issue #13: scan errors with jobs left are logged as ERR rows first, then the
// jobs run and their rows follow in scan order.
TEST_F(GuiTest, ScanErrorsComeFirstAndJobsStillRun)
{
    const fs::path in = root / "in";
    const std::vector<std::string> names{"a.jpg", "bad.jpg", "c.jpg", "d.jpg", "e.jpg"};
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == "bad.jpg")
            testutil::writeFile(in / names[i], {1, 2, 3, 4});
        else // the first job is by far the largest: with two or more workers it
             // finishes last, so rows appended in completion order would show
            makeJpeg(in / names[i], i == 0 ? 640 : 64, static_cast<std::uint32_t>(i));
    }
    const std::vector<fs::path> locked{in / "locked1", in / "sub" / "locked2"};
    for (const fs::path &l : locked)
        makeJpeg(l / "hidden.jpg");
    makeJpeg(in / "sub" / "f.jpg");
    // Give the permissions back even if an assertion returns early, so that
    // QTemporaryDir can remove the tree.
    struct Unlock
    {
        const std::vector<fs::path> &dirs;
        ~Unlock()
        {
            std::error_code ec;
            for (const fs::path &d : dirs)
                fs::permissions(d, fs::perms::owner_all, fs::perm_options::add, ec);
        }
    } unlock{locked};
    for (const fs::path &l : locked)
        fs::permissions(l, fs::perms::none);
    std::error_code ec;
    if (fs::directory_iterator(locked[0], ec); !ec)
        GTEST_SKIP() << "permissions do not stop reading (root?)";

    TestDialog d;
    fill(d, in, root / "out");
    run(d);
    EXPECT_TRUE(d.messages.isEmpty());

    ProcessLogModel *m = model(d);
    ASSERT_EQ(m->rowCount(), 8);
    // The scan errors first, in scan order.
    for (int i = 0; i < 2; ++i) {
        EXPECT_EQ(m->report(i).input, locked[static_cast<std::size_t>(i)]) << i;
        EXPECT_EQ(m->report(i).status, batch::Status::Failed) << i;
        EXPECT_FALSE(m->report(i).message.empty()) << i;
        EXPECT_EQ(m->index(i, ProcessLogModel::Status).data().toString(), "ERR") << i;
    }
    // Then every job, sorted by input as scan() returns them.
    const std::vector<fs::path> jobs{in / "a.jpg", in / "bad.jpg", in / "c.jpg",
                                     in / "d.jpg", in / "e.jpg",   in / "sub" / "f.jpg"};
    for (std::size_t j = 0; j < jobs.size(); ++j) {
        const int row = 2 + static_cast<int>(j);
        const batch::FileReport &r = m->report(row);
        EXPECT_EQ(r.input, jobs[j]) << row;
        if (jobs[j].filename() == "bad.jpg") {
            EXPECT_EQ(r.status, batch::Status::Failed) << row;
            EXPECT_FALSE(fs::exists(root / "out" / "bad.jpg"));
        } else {
            EXPECT_NE(r.status, batch::Status::Failed) << row << ": " << r.message;
            EXPECT_TRUE(fs::exists(root / "out" / fs::relative(jobs[j], in))) << row;
        }
    }
    EXPECT_FALSE(fs::exists(root / "out" / "locked1"));
}

// A refused attempt must not leave the previous rows behind.
TEST_F(GuiTest, RefusedAttemptClearsTheLog)
{
    const fs::path in = makeJpeg(root / "photo.jpg");
    TestDialog d;
    fill(d, in, root / "out.jpg");
    run(d);
    ASSERT_EQ(model(d)->rowCount(), 1);
    fill(d, root / "missing.jpg", root / "out2.jpg");
    run(d);
    EXPECT_EQ(d.messages.size(), 1);
    EXPECT_EQ(model(d)->rowCount(), 0);
}

TEST_F(GuiTest, CyrillicPaths)
{
    const fs::path in = makeJpeg(root / fs::path(u"вход") / fs::path(u"фото.jpg"));
    const fs::path out = root / fs::path(u"выход") / fs::path(u"результат.jpg");
    TestDialog d;
    fill(d, in, out);
    run(d);
    EXPECT_TRUE(d.messages.isEmpty());
    EXPECT_TRUE(fs::exists(out));
    ASSERT_EQ(model(d)->rowCount(), 1);
    EXPECT_EQ(model(d)->index(0, ProcessLogModel::File).data().toString(), toQString(in));
    EXPECT_EQ(toPath(toQString(out)), out);
}

TEST_F(GuiTest, EmptyOrMissingPathsDoNotStart)
{
    const fs::path in = makeJpeg(root / "photo.jpg");
    TestDialog d;
    fill(d, {}, root / "out.jpg");
    start(d);
    EXPECT_EQ(d.messages.size(), 1);
    EXPECT_FALSE(d.isRunning());

    fill(d, in, {});
    start(d);
    EXPECT_EQ(d.messages.size(), 2);
    EXPECT_FALSE(d.isRunning());

    fill(d, root / "missing.jpg", root / "out.jpg");
    run(d);
    EXPECT_EQ(d.messages.size(), 3);
    EXPECT_FALSE(d.isRunning());
    EXPECT_FALSE(fs::exists(root / "out.jpg"));
    EXPECT_EQ(model(d)->rowCount(), 0);

    fs::create_directories(root / "empty");
    fill(d, root / "empty", root / "out");
    run(d);
    EXPECT_EQ(d.messages.size(), 4);
    EXPECT_FALSE(d.isRunning());
}

TEST_F(GuiTest, InPlaceNeedsOverwrite)
{
    const fs::path in = makeJpeg(root / "photo.jpg", 128, 3);
    const auto before = testutil::readFile(in);
    TestDialog d;
    fill(d, in, in, false);
    run(d);
    EXPECT_EQ(d.messages.size(), 1);
    EXPECT_FALSE(d.isRunning());
    EXPECT_EQ(testutil::readFile(in), before);

    // The same file reached through an output directory.
    fill(d, in, root, false);
    run(d);
    EXPECT_EQ(d.messages.size(), 2);
    EXPECT_FALSE(d.isRunning());

    // The same file under another name: not lexically equal, so only
    // equivalent() sees it.
    std::error_code ec;
    fs::create_hard_link(in, root / "link.jpg", ec);
    if (!ec) {
        fill(d, in, root / "link.jpg", false);
        run(d);
        EXPECT_EQ(d.messages.size(), 3);
        EXPECT_FALSE(d.isRunning());
        fs::remove(root / "link.jpg");
    }

    fill(d, in, in, true);
    run(d);
    EXPECT_EQ(d.messages.size(), ec ? 2 : 3);
    ASSERT_EQ(model(d)->rowCount(), 1);
    EXPECT_NE(model(d)->report(0).status, batch::Status::Failed);
}

TEST_F(GuiTest, ExistingOutputIsKeptWithoutOverwrite)
{
    const fs::path in = makeJpeg(root / "in.jpg");
    const fs::path out = makeJpeg(root / "out.jpg", 64, 9);
    const auto before = testutil::readFile(out);
    TestDialog d;
    fill(d, in, out, false);
    run(d);
    ASSERT_EQ(model(d)->rowCount(), 1);
    EXPECT_EQ(model(d)->report(0).status, batch::Status::Failed);
    EXPECT_EQ(testutil::readFile(out), before);

    fill(d, in, out, true);
    run(d);
    EXPECT_NE(model(d)->report(0).status, batch::Status::Failed);
    EXPECT_NE(testutil::readFile(out), before);
}

TEST_F(GuiTest, OverwriteIsPersisted)
{
    {
        TestDialog d;
        child<QCheckBox>(d, "overwriteCheckBox")->setChecked(true);
    }
    TestDialog d;
    EXPECT_TRUE(child<QCheckBox>(d, "overwriteCheckBox")->isChecked());
}

TEST_F(GuiTest, ExtraOptionsButtonIsGone)
{
    TestDialog d;
    EXPECT_EQ(d.findChild<QPushButton *>("btnExtraOptions"), nullptr);
}

// Many files so that the run is still going when the dialog is closed.
TEST_F(GuiTest, CloseDuringWorkCancelsAndClosesCleanly)
{
    const int count = 4 * MainDialog::workerPool()->maxThreadCount() + 20;
    for (int i = 0; i < count; ++i)
        makeJpeg(root / "in" / ("p" + std::to_string(i) + ".jpg"), 256, static_cast<std::uint32_t>(i));
    {
        TestDialog d;
        fill(d, root / "in", root / "out");
        d.show();
        bool visibleAtRunFinished = true;
        QObject::connect(&d, &MainDialog::runFinished, &d, [&] {
            visibleAtRunFinished = d.isVisible();
        });
        whenProcessingStarts(d, [&] { d.close(); });
        EXPECT_EQ(d.confirmCalls, 1);
        // Closing waits for the workers: still visible right now.
        EXPECT_TRUE(d.isVisible());
        ASSERT_TRUE(waitUntil([&] { return !d.isRunning() && !d.isVisible(); }));
        EXPECT_FALSE(visibleAtRunFinished); // closed before runFinished
        EXPECT_LT(model(d)->rowCount(), count);
        std::size_t written = 0;
        if (fs::exists(root / "out"))
            for (const auto &e : fs::directory_iterator(root / "out"))
                written += e.is_regular_file();
        EXPECT_LT(written, static_cast<std::size_t>(count));
    }
    // Nothing is left running; a new dialog works.
    TestDialog d2;
    fill(d2, root / "in" / "p0.jpg", root / "single.jpg");
    run(d2);
    EXPECT_TRUE(fs::exists(root / "single.jpg"));
}

// The confirmation box runs an event loop in which the run may finish; the
// dialog must then close at once, not wait for a `finished` that never comes.
TEST_F(GuiTest, RunFinishesWhileAskingToInterrupt)
{
    for (int i = 0; i < 5; ++i)
        makeJpeg(root / "in" / ("p" + std::to_string(i) + ".jpg"), 128, static_cast<std::uint32_t>(i));
    TestDialog d;
    d.finishWhileAsking = true;
    fill(d, root / "in", root / "out");
    d.show();
    // No result delivered yet when processing starts: the run is still going.
    whenProcessingStarts(d, [&] { d.close(); });
    EXPECT_EQ(d.confirmCalls, 1);
    EXPECT_TRUE(d.processingOnEntry);
    EXPECT_FALSE(d.processingOnReturn);
    EXPECT_FALSE(d.isVisible());
    EXPECT_FALSE(d.isRunning());
    EXPECT_EQ(model(d)->rowCount(), 5);
}

// path::u16string() throws for a name that is not UTF-8; it used to
// terminate the program from data() and from the scan error message.
TEST_F(GuiTest, NonUtf8FileNameDoesNotTerminate)
{
#ifdef _WIN32
    GTEST_SKIP() << "POSIX file names only";
#else
    const fs::path bad = root / "in" / "a\xff.jpg";
    try {
        makeJpeg(bad);
    } catch (const std::exception &) {
        GTEST_SKIP() << "the file system rejects the name";
    }
    if (!fs::exists(bad))
        GTEST_SKIP() << "the file system rejects the name";
    TestDialog d;
    fill(d, root / "in", root / "out");
    run(d);
    ASSERT_EQ(model(d)->rowCount(), 1);
    EXPECT_FALSE(model(d)->index(0, ProcessLogModel::File).data().toString().isEmpty());
    EXPECT_TRUE(fs::exists(root / "out" / "a\xff.jpg"));
#endif
}

// Answering No must not close the dialog even if the run ended meanwhile.
TEST_F(GuiTest, DeclinedInterruptStaysOpenWhenRunFinishes)
{
    for (int i = 0; i < 3; ++i)
        makeJpeg(root / "in" / ("p" + std::to_string(i) + ".jpg"), 128, static_cast<std::uint32_t>(i));
    TestDialog d;
    d.interrupt = false;
    d.finishWhileAsking = true;
    fill(d, root / "in", root / "out");
    d.show();
    whenProcessingStarts(d, [&] { d.close(); });
    EXPECT_EQ(d.confirmCalls, 1);
    EXPECT_TRUE(d.processingOnEntry);
    EXPECT_FALSE(d.processingOnReturn);
    EXPECT_FALSE(d.isRunning());
    EXPECT_TRUE(d.isVisible());
}

TEST_F(GuiTest, DeclinedInterruptKeepsRunning)
{
    for (int i = 0; i < 10; ++i)
        makeJpeg(root / "in" / ("p" + std::to_string(i) + ".jpg"), 128, static_cast<std::uint32_t>(i));
    TestDialog d;
    d.interrupt = false;
    fill(d, root / "in", root / "out");
    d.show();
    whenProcessingStarts(d, [&] { d.close(); });
    ASSERT_TRUE(waitUntil([&] { return !d.isRunning(); }));
    EXPECT_TRUE(d.isVisible());
    EXPECT_EQ(model(d)->rowCount(), 10);
}

TEST_F(GuiTest, DestroyingDuringWorkIsSafe)
{
    for (int i = 0; i < 30; ++i)
        makeJpeg(root / "in" / ("p" + std::to_string(i) + ".jpg"), 256, static_cast<std::uint32_t>(i));
    {
        TestDialog d;
        fill(d, root / "in", root / "out");
        whenProcessingStarts(d, [] {});
        ASSERT_EQ(d.state(), MainDialog::State::Processing);
    }
    QCoreApplication::processEvents();
}

// Issue #12: the scan runs on a worker thread. Start returns at once in the
// Scanning state with the controls disabled; the run then goes on as before.
TEST_F(GuiTest, ScanDoesNotBlockStart)
{
    makeJpeg(root / "in" / "a.jpg", 128, 1);
    makeJpeg(root / "in" / "sub" / "b.jpg", 128, 2);
    TestDialog d;
    d.gate = std::make_shared<ScanGate>();
    fill(d, root / "in", root / "out");
    QElapsedTimer timer;
    timer.start();
    start(d);
    // A scan on the main thread would hold Start until the gate times out.
    EXPECT_LT(timer.elapsed(), 5000);
    ASSERT_TRUE(waitUntil([&] { return d.gate->entered.load(); }));
    // The scan is held, and the dialog keeps handling events meanwhile.
    for (int i = 0; i < 10; ++i)
        QCoreApplication::processEvents();
    EXPECT_EQ(d.state(), MainDialog::State::Scanning);
    EXPECT_FALSE(child<QDialogButtonBox>(d, "buttonBox")->button(QDialogButtonBox::Ok)->isEnabled());
    EXPECT_FALSE(child<QLineEdit>(d, "inputLineEdit")->isEnabled());
    EXPECT_EQ(model(d)->rowCount(), 0);
    start(d); // the disabled button does nothing
    d.gate->release();
    ASSERT_TRUE(waitUntil([&] { return !d.isRunning(); }));
    EXPECT_EQ(d.runsFinished, 1);
    EXPECT_TRUE(d.messages.isEmpty());
    EXPECT_EQ(model(d)->rowCount(), 2);
    EXPECT_TRUE(fs::exists(root / "out" / "a.jpg"));
    EXPECT_TRUE(fs::exists(root / "out" / "sub" / "b.jpg"));
    EXPECT_TRUE(child<QDialogButtonBox>(d, "buttonBox")->button(QDialogButtonBox::Ok)->isEnabled());
    EXPECT_TRUE(child<QLineEdit>(d, "inputLineEdit")->isEnabled());
    EXPECT_FALSE(d.gate->stopSeen); // a scan that is not abandoned is not stopped
}

// Issue #12: closing while scanning closes at once without asking (nothing is
// written yet), and the scan's result is ignored: no rows, no files, no
// message, no processing. Issue #22: the scan is told to stop, so its worker
// ends without the gate being released.
TEST_F(GuiTest, CloseDuringScanIgnoresTheResult)
{
    for (int i = 0; i < 5; ++i)
        makeJpeg(root / "in" / ("p" + std::to_string(i) + ".jpg"), 64, static_cast<std::uint32_t>(i));
    TestDialog d;
    d.gate = std::make_shared<ScanGate>();
    fill(d, root / "in", root / "out");
    d.show();
    bool processingStarted = false;
    QObject::connect(&d, &MainDialog::processingStarted, &d, [&] { processingStarted = true; });
    bool visibleAtRunFinished = true;
    QObject::connect(&d, &MainDialog::runFinished, &d, [&] {
        visibleAtRunFinished = d.isVisible();
    });
    start(d);
    ASSERT_TRUE(waitUntil([&] { return d.gate->entered.load(); }));
    ASSERT_EQ(d.state(), MainDialog::State::Scanning);
    d.close();
    EXPECT_FALSE(visibleAtRunFinished); // closed before runFinished
    EXPECT_EQ(d.confirmCalls, 0);
    EXPECT_FALSE(d.isVisible());
    EXPECT_EQ(d.state(), MainDialog::State::Idle);
    EXPECT_EQ(d.runsFinished, 1);
    drainWorkers();
    EXPECT_TRUE(d.gate->stopSeen);
    EXPECT_FALSE(processingStarted);
    EXPECT_EQ(d.runsFinished, 1);
    EXPECT_EQ(model(d)->rowCount(), 0);
    EXPECT_FALSE(fs::exists(root / "out"));
    EXPECT_TRUE(d.messages.isEmpty());
    EXPECT_TRUE(child<QLineEdit>(d, "inputLineEdit")->isEnabled());

    // A refusal from an abandoned scan is not shown either, even when the
    // scan has already ended and its `finished` is queued (the stop then
    // comes too late to keep the refusal from being made).
    d.gate.reset();
    fill(d, root / "missing", root / "out");
    d.show();
    start(d);
    MainDialog::workerPool()->waitForDone(); // no processEvents: `finished` stays queued
    ASSERT_EQ(d.state(), MainDialog::State::Scanning);
    d.close();
    drainWorkers();
    EXPECT_TRUE(d.messages.isEmpty());
    EXPECT_FALSE(d.isVisible());
}

// Issue #12: an abandoned scan's result must not reach a later run, even if it
// arrives while that run is going.
TEST_F(GuiTest, AbandonedScanDoesNotReachTheNextRun)
{
    makeJpeg(root / "a" / "a.jpg", 64, 1);
    makeJpeg(root / "b" / "b.jpg", 64, 2);
    TestDialog d;
    fill(d, root / "a", root / "outA");
    d.show();
    start(d);
    d.close(); // abandons scan A, whose `finished` may still be queued
    d.show();
    fill(d, root / "b", root / "outB");
    run(d);
    drainWorkers();
    EXPECT_FALSE(d.isRunning());
    EXPECT_TRUE(d.messages.isEmpty());
    ASSERT_EQ(model(d)->rowCount(), 1);
    EXPECT_EQ(model(d)->report(0).input, root / "b" / "b.jpg");
    EXPECT_TRUE(fs::exists(root / "outB" / "b.jpg"));
    EXPECT_FALSE(fs::exists(root / "outA"));
}

// Destroying the dialog while scanning neither waits for the scan nor
// crashes when the scan ends. Issue #22: the scan is told to stop, so the
// thread pool (which QApplication's destructor waits for) empties soon.
TEST_F(GuiTest, DestroyingDuringScanIsSafe)
{
    makeJpeg(root / "in" / "a.jpg");
    const auto gate = std::make_shared<ScanGate>();
    QElapsedTimer timer;
    {
        TestDialog d;
        d.gate = gate;
        fill(d, root / "in", root / "out");
        start(d);
        ASSERT_TRUE(waitUntil([&] { return gate->entered.load(); }));
        ASSERT_EQ(d.state(), MainDialog::State::Scanning);
        timer.start();
    }
    // A destructor waiting for the scan would wait for the gate's timeout.
    EXPECT_LT(timer.elapsed(), 5000);
    // A scan that is not stopped would hold the pool until the gate's timeout.
    timer.restart();
    drainWorkers();
    EXPECT_LT(timer.elapsed(), 5000);
    EXPECT_TRUE(gate->stopSeen);
    EXPECT_FALSE(fs::exists(root / "out"));
}

// Issue #16: Stop during processing asks, then keeps the dialog open: no new
// files start, the running ones finish and keep their rows, the controls come
// back, and a new run works. The files are held at a gate, so that exactly
// one is processed before Stop whatever the speed of the machine.
TEST_F(GuiTest, StopDuringProcessingKeepsTheDialogOpen)
{
    const int count = MainDialog::workerPool()->maxThreadCount() + 8;
    makeJpegs(root / "in", count, 256);
    TestDialog d;
    d.jobGate = std::make_shared<JobGate>();
    fill(d, root / "in", root / "out");
    d.show();
    expectIdleControls(d);
    start(d);
    EXPECT_FALSE(okButton(d)->isVisible());
    EXPECT_TRUE(stopButton(d)->isVisible());
    // Let one file through and Stop once it is being written: it is past the
    // stop check, the others are held.
    ASSERT_TRUE(waitUntil([&] { return d.jobGate->arrived.load() > 0; }));
    d.jobGate->allow(1);
    ASSERT_TRUE(waitUntil([&] { return filesIn(root / "out") > 0; }));
    ASSERT_TRUE(d.isRunning());
    stop(d);
    EXPECT_EQ(d.confirmCalls, 1);
    EXPECT_TRUE(d.processingOnEntry);
    EXPECT_EQ(d.state(), MainDialog::State::Processing); // the running files finish
    EXPECT_FALSE(stopButton(d)->isEnabled());
    EXPECT_EQ(progressFormat(d), "Finishing...");
    stop(d); // already stopping: no second question
    EXPECT_EQ(d.confirmCalls, 1);
    d.jobGate->open(); // the held files see the stop and are skipped

    ASSERT_TRUE(waitUntil([&] { return !d.isRunning(); }));
    EXPECT_TRUE(d.isVisible());
    EXPECT_EQ(d.runsFinished, 1);
    EXPECT_TRUE(d.messages.isEmpty());
    expectIdleControls(d);
    const int rows = model(d)->rowCount();
    EXPECT_EQ(rows, 1);
    EXPECT_EQ(progressFormat(d), QStringLiteral("Cancelled: %1/%2").arg(rows).arg(count));
    EXPECT_EQ(child<QProgressBar>(d, "progressBar")->value(), rows);
    // Every file written has its row (the running ones included) and nothing
    // else is written, even after every worker is done.
    for (int i = 0; i < rows; ++i) {
        const batch::FileReport &r = model(d)->report(i);
        EXPECT_NE(r.status, batch::Status::Failed) << i << ": " << r.message;
        EXPECT_TRUE(fs::exists(r.output)) << i;
    }
    drainWorkers();
    EXPECT_EQ(filesIn(root / "out"), static_cast<std::size_t>(rows));
    EXPECT_EQ(model(d)->rowCount(), rows);

    // A new run after the stop processes everything.
    d.jobGate = nullptr;
    fill(d, root / "in", root / "out2");
    run(d);
    EXPECT_EQ(d.runsFinished, 2);
    EXPECT_EQ(model(d)->rowCount(), count);
    EXPECT_EQ(filesIn(root / "out2"), static_cast<std::size_t>(count));
    EXPECT_EQ(progressFormat(d), "%v/%m");
    expectIdleControls(d);
}

// Issue #16: Stop while scanning asks, then abandons the scan at once and keeps
// the dialog open; the scan's result is ignored. Issue #22: the scan is told
// to stop, so its worker ends without the gate being released.
TEST_F(GuiTest, StopDuringScanKeepsTheDialogOpen)
{
    makeJpegs(root / "in", 3, 64);
    TestDialog d;
    d.gate = std::make_shared<ScanGate>();
    fill(d, root / "in", root / "out");
    d.show();
    bool processingStarted = false;
    QObject::connect(&d, &MainDialog::processingStarted, &d, [&] { processingStarted = true; });
    start(d);
    ASSERT_TRUE(waitUntil([&] { return d.gate->entered.load(); }));
    ASSERT_EQ(d.state(), MainDialog::State::Scanning);
    stop(d);
    EXPECT_EQ(d.confirmCalls, 1);
    EXPECT_EQ(d.state(), MainDialog::State::Idle);
    EXPECT_EQ(d.runsFinished, 1);
    EXPECT_TRUE(d.isVisible());
    expectIdleControls(d);
    EXPECT_EQ(progressFormat(d), "Cancelled");
    drainWorkers();
    EXPECT_TRUE(d.gate->stopSeen);
    EXPECT_FALSE(processingStarted);
    EXPECT_EQ(d.runsFinished, 1);
    EXPECT_EQ(model(d)->rowCount(), 0);
    EXPECT_FALSE(fs::exists(root / "out"));
    EXPECT_TRUE(d.messages.isEmpty());

    // A new run after the stop.
    d.gate.reset();
    run(d);
    EXPECT_EQ(d.runsFinished, 2);
    EXPECT_EQ(model(d)->rowCount(), 3);
    EXPECT_EQ(filesIn(root / "out"), 3U);
}

// Stop accepted when every file has already been processed (the last row is
// in, the run's `finished` not yet handled): nothing is skipped, so the run
// ends as a plain finished one, not stuck at "Finishing...".
TEST_F(GuiTest, StopTooLateToSkipEndsAsFinished)
{
    const int count = 3;
    makeJpegs(root / "in", count, 64);
    TestDialog d;
    fill(d, root / "in", root / "out");
    d.show();
    bool stopped = false;
    QObject::connect(model(d), &QAbstractItemModel::rowsInserted, &d, [&] {
        if (model(d)->rowCount() == count && !stopped) {
            stopped = true;
            stop(d);
            EXPECT_EQ(progressFormat(d), "Finishing...");
        }
    });
    run(d);
    ASSERT_TRUE(stopped);
    EXPECT_EQ(d.confirmCalls, 1);
    EXPECT_EQ(model(d)->rowCount(), count);
    EXPECT_EQ(progressFormat(d), "%v/%m");
    EXPECT_EQ(child<QProgressBar>(d, "progressBar")->value(), count);
    expectIdleControls(d);
}

TEST_F(GuiTest, DeclinedStopKeepsRunning)
{
    makeJpegs(root / "in", 10, 128);
    TestDialog d;
    d.interrupt = false;
    fill(d, root / "in", root / "out");
    d.show();
    whenProcessingStarts(d, [&] { stop(d); });
    EXPECT_EQ(d.confirmCalls, 1);
    ASSERT_TRUE(waitUntil([&] { return !d.isRunning(); }));
    EXPECT_TRUE(d.isVisible());
    EXPECT_EQ(model(d)->rowCount(), 10);
    EXPECT_EQ(progressFormat(d), "%v/%m");
}

// The run ends while the Stop question is open: Yes then changes nothing.
TEST_F(GuiTest, RunFinishesWhileAskingToStop)
{
    makeJpegs(root / "in", 5, 128);
    TestDialog d;
    d.finishWhileAsking = true;
    fill(d, root / "in", root / "out");
    d.show();
    whenProcessingStarts(d, [&] { stop(d); });
    EXPECT_EQ(d.confirmCalls, 1);
    EXPECT_TRUE(d.processingOnEntry);
    EXPECT_FALSE(d.processingOnReturn);
    EXPECT_FALSE(d.isRunning());
    EXPECT_TRUE(d.isVisible());
    EXPECT_EQ(d.runsFinished, 1);
    EXPECT_EQ(model(d)->rowCount(), 5);
    EXPECT_EQ(progressFormat(d), "%v/%m");
    expectIdleControls(d);
}

// Qt 6.4's raster painting runs parts of a paint on Qt's global thread pool
// and waits for them. The workers used to run there too and keep every
// thread until the run ended, so the dialog could not repaint during a run
// (with Qt 6.4, StopDuringProcessingKeepsTheDialogOpen then hung on the gate).
// The scan and every file run on the worker pool, never on the global one.
TEST_F(GuiTest, WorkersRunOffTheGlobalPool)
{
    makeJpegs(root / "in", 3, 64);
    TestDialog d;
    d.poolCheck = std::make_shared<PoolCheck>();
    fill(d, root / "in", root / "out");
    run(d);
    EXPECT_EQ(model(d)->rowCount(), 3);
    EXPECT_EQ(d.poolCheck->onGlobal.load(), 0);
    EXPECT_EQ(d.poolCheck->onWorker.load(), 1 + 3); // the scan and each file
}

// Stop while the close confirmation is open is ignored; the answer to closing
// decides.
TEST_F(GuiTest, StopWhileAskingToCloseIsIgnored)
{
    const int count = 4 * MainDialog::workerPool()->maxThreadCount() + 20;
    makeJpegs(root / "in", count, 256);
    TestDialog d;
    fill(d, root / "in", root / "out");
    d.show();
    d.whileAsking = [&] {
        d.whileAsking = nullptr;
        stop(d);
    };
    whenProcessingStarts(d, [&] { d.close(); });
    EXPECT_EQ(d.confirmCalls, 1);
    ASSERT_TRUE(waitUntil([&] { return !d.isRunning(); }));
    EXPECT_FALSE(d.isVisible()); // closed, as answered
    EXPECT_EQ(d.runsFinished, 1);
}

// Closing after Stop closes once the running files finish, without asking
// again.
TEST_F(GuiTest, CloseWhileStoppingClosesWithoutAsking)
{
    const int count = 4 * MainDialog::workerPool()->maxThreadCount() + 20;
    makeJpegs(root / "in", count, 256);
    TestDialog d;
    fill(d, root / "in", root / "out");
    d.show();
    whenProcessingStarts(d, [&] {
        stop(d);
        d.close();
    });
    EXPECT_EQ(d.confirmCalls, 1);
    ASSERT_TRUE(waitUntil([&] { return !d.isRunning() && !d.isVisible(); }));
    EXPECT_EQ(d.runsFinished, 1);
    EXPECT_LT(model(d)->rowCount(), count);
}

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("jpeg-archiver-tests");
    QCoreApplication::setApplicationName("gui_tests");
    // Keep the settings out of the user's profile.
    QTemporaryDir settingsDir;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
