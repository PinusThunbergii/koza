# Development

On Linux x86-64 install Git, Python 3, curl, tar, CMake 3.22+, Ninja, Clang with ASan/UBSan, clang-format, clang-tidy, ARM GCC and ARM binutils. Run `./tools/check.sh` from checkout. The first run downloads the [portable Renode release](https://github.com/renode/renode/releases/tag/v1.17.1) and checks its pinned SHA-256. For offline builds export RENODE with the absolute path to an installed executable.

After editing C use `clang-format -i path/to/file.c`. The check runs formatting, static analysis, host tests, ARM linking with memory limits and the [Renode machine](https://renode.readthedocs.io/en/latest/basic/machines.html). See build/reports for JUnit and section sizes. Use `ctest --test-dir build/arm -V` for the monitor transcript. The ELF and map in build/arm are simulator artifacts. There is no device access in these tests.

The proposed CI provider is GitHub Actions. Pushes, pull requests and manual runs archive simulator artifacts and reports. Device updates and public release publication are outside this workflow.
