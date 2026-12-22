// The Mac app's program: starts the Setup built for this Mac, Apple Silicon
// ("Nectar Setup-arm64") or Intel ("Nectar Setup-x64"), beside it in
// Contents/MacOS. Built for both (clang -arch arm64 -arch x86_64).
#include <libgen.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

int main(int argc, char** argv) {
    char self[PATH_MAX], real[PATH_MAX];
    uint32_t size = sizeof self;
    if (_NSGetExecutablePath(self, &size) != 0 || !realpath(self, real)) return 1;
    // Apple Silicon (also when this runs under Rosetta).
    int arm = 0;
    size_t n = sizeof arm;
    if (sysctlbyname("hw.optional.arm64", &arm, &n, NULL, 0) != 0) arm = 0;
    char target[PATH_MAX];
    snprintf(target, sizeof target, "%s/Nectar Setup-%s", dirname(real), arm ? "arm64" : "x64");
    argv[0] = target;
    execv(target, argv);
    perror(target);
    return 1;
}
