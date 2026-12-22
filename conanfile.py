from conan import ConanFile
from conan.tools.cmake import CMakeDeps, CMakeToolchain, cmake_layout


class JpegArchiverConan(ConanFile):
    """Dependencies of jpeg-archiver.

    Only installs dependencies and generates the CMake toolchain and presets;
    the project is then configured and built with plain CMake:

        conan install . --build=missing -s build_type=Debug
        cmake --preset conan-debug
        cmake --build --preset conan-debug
        ctest --preset conan-debug --output-on-failure
    """

    settings = "os", "compiler", "build_type", "arch"
    options = {
        # Mirror the CMake options BUILD_GUI and BUILD_TESTS.
        "build_gui": [True, False],
        "build_tests": [True, False],
        # Take Qt from Conan instead of the system (or the official installer).
        "with_qt": [True, False],
    }
    default_options = {
        "build_gui": True,
        "build_tests": True,
        "with_qt": False,
        # Qt from Conan: only qtbase (Widgets and Concurrent) is needed; leave
        # out what the GUI does not use to shorten a build from source.
        "qt/*:shared": True,
        "qt/*:openssl": False,
        "qt/*:with_icu": False,
        "qt/*:with_sqlite3": False,
        "qt/*:with_pq": False,
        "qt/*:with_odbc": False,
        "qt/*:with_openal": False,
    }

    def requirements(self):
        self.requires("libjpeg-turbo/3.2.2")
        if self.options.build_tests:
            self.requires("gtest/1.18.0")
        # Qt is needed only for the GUI; without with_qt CMake finds it in the
        # system (on Windows: the official Qt installer).
        if self.options.build_gui and self.options.with_qt:
            self.requires("qt/6.8.5")

    def layout(self):
        cmake_layout(self)

    def generate(self):
        CMakeDeps(self).generate()

        tc = CMakeToolchain(self)
        # CMakeLists.txt sets the C++ standard (23, no extensions); do not let
        # the profile's compiler.cppstd override it.
        tc.blocks.remove("cppstd")
        tc.cache_variables["BUILD_GUI"] = bool(self.options.build_gui)
        tc.cache_variables["BUILD_TESTS"] = bool(self.options.build_tests)
        tc.generate()
