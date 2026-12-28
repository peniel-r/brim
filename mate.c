// Build script, run by build.ps1: mate <debug|release|asan> [test]
#define MATE_IMPLEMENTATION
#include "vendor/mate/mate.h"

#define DEFINES "-DUNICODE -D_UNICODE -DNOMINMAX -isystem ./vendor/base -isystem ./vendor/clay -isystem ./build-support/clay -isystem ./vendor/toml "
#define STRICT  "-Wall -Wextra -Wpedantic -Werror "
#define C_FLAGS "-std=c23 " STRICT DEFINES
// The Windows C++ headers do not pass -Wpedantic
#define CPP_FLAGS "-std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror " DEFINES

typedef struct {
  char *name;
  char *directory;
  char *flags;
  Target target;
  char *winrt, *winrt_strings; // The toolchains have different import libraries for the Windows Runtime
} Mode;

static Mode find_mode(char *name) {
  // Release and debug use the same compiler as WMStack. Zig has no AddressSanitizer runtime for
  // Windows, so the asan mode uses LLVM's own Clang; it only builds the tests.
  // Without -target, Zig compiles for the processor of this PC, and a release would crash on others.
  Target zig = {.compiler = "zig cc -target x86_64-windows-gnu", .compilerFamily = COMPILER_CLANG, .ar = "zig ar"};
  Target llvm = {.compiler = "clang", .compilerFamily = COMPILER_CLANG, .ar = "llvm-ar"};
  Mode modes[] = {
      {"debug", "./build/debug", "-g -O0 -fsanitize=undefined ", zig, "api-ms-win-core-winrt-l1-1-0", "api-ms-win-core-winrt-string-l1-1-0"},
      {"release", "./build/release", "-O2 -DNDEBUG -fno-sanitize=undefined -ffunction-sections -fdata-sections ", zig, "api-ms-win-core-winrt-l1-1-0", "api-ms-win-core-winrt-string-l1-1-0"},
      {"asan", "./build/asan", "-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all -D_WIN32_WINNT=0x0A00 ", llvm, "runtimeobject", "runtimeobject"},
  };
  for (size_t i = 0; i < ARR_LEN(modes); i++) {
    if (strcmp(modes[i].name, name) == 0) return modes[i];
  }
  fprintf(stderr, "unknown mode: %s\n", name);
  exit(2);
}

static char *join(char *a, char *b) {
  return F(mate_state.arena, "%s%s", a, b).data;
}

int main(int argc, char **argv) {
  Mode mode = find_mode(argc > 1 ? argv[1] : "debug");
  bool test = argc > 2 && strcmp(argv[2], "test") == 0;
  CreateConfig((MateOptions){
      .scriptCompiler = {.compiler = "zig cc", .compilerFamily = COMPILER_CLANG},
      .buildDirectory = mode.directory,
      .rebuildFlags = "-w",
  });
  int result = 0;

  StartBuildEx(argc, argv);
  {
    StaticLib lua = CreateStaticLib((StaticLibOptions){
        .output = "lua", .target = mode.target, .flags = join("-std=c99 -w ", mode.flags), .arFlags = "rcs"});
    AddFile(lua, "./vendor/lua/*.c");
    InstallStaticLib(lua);

    StaticLib toml = CreateStaticLib((StaticLibOptions){
        .output = "toml", .target = mode.target, .flags = join("-std=c17 -w ", mode.flags), .arFlags = "rcs"});
    AddFile(toml, "./vendor/toml/*.c");
    InstallStaticLib(toml);

    StaticLib render = CreateStaticLib((StaticLibOptions){
        .output = "render", .target = mode.target, .flags = join(CPP_FLAGS, mode.flags), .arFlags = "rcs"});
    AddIncludePaths(render, "./src");
    AddFile(render, "./src/render/render.cpp");
    InstallStaticLib(render);

    // Everything except drawing and the windows. The tests cover this, and the SVG files of the renderer
    StaticLib core = CreateStaticLib((StaticLibOptions){
        .output = "core", .target = mode.target, .flags = join(C_FLAGS, mode.flags), .arFlags = "rcs"});
    AddIncludePaths(core, "./src", "./vendor/lua");
    AddFile(core, "./src/base/*.c", "./src/platform/*.c", "./src/script/*.c", "./src/panels/*.c", "./src/widgets/*.c", "./src/client/client.c", "./src/ipc/*.c");
    InstallStaticLib(core);

    if (test || strcmp(mode.name, "asan") == 0) {
      Executable tests = CreateExecutable((ExecutableOptions){
          .output = "tests", .target = mode.target, .flags = join(C_FLAGS, mode.flags)});
      AddIncludePaths(tests, "./src", "./vendor/lua");
      AddFile(tests, "./tests/*.c");
      LinkStaticLib(tests, render);
      LinkStaticLib(tests, core);
      LinkStaticLib(tests, lua);
      LinkStaticLib(tests, toml);
      LinkSystemLibraries(tests, "advapi32", "gdi32", "psapi", "ole32", "oleaut32", "shell32", "iphlpapi", "powrprof", "shcore", "d3d11", "dxgi", "d2d1", "dwrite", "dcomp", "dxguid", "uuid", mode.winrt, mode.winrt_strings);
      InstallExecutable(tests);
      result = RunCommand(tests.outputPath);
    } else {
      // The icon of the executable: Zig's resource compiler writes a .res file that the linker takes as it is
      char *icon = F(mate_state.arena, "%s/brim.res", mode.directory).data;
      if (RunCommandF("zig rc /fo \"%s\" src/app/brim.rc", icon) != 0) {
        fprintf(stderr, "the icon could not be compiled\n");
        exit(1);
      }

      bool release = strcmp(mode.name, "release") == 0;
      Executable brim = CreateExecutable((ExecutableOptions){
          .output = "brim", .target = mode.target, .flags = join(C_FLAGS, mode.flags), .libs = icon,
          .linkerFlags = release ? "-Wl,--subsystem,windows -Wl,--gc-sections -s" : "-Wl,--subsystem,windows"});
      AddIncludePaths(brim, "./src", "./vendor/lua");
      AddFile(brim, "./src/app/*.c");
      LinkStaticLib(brim, render);
      LinkStaticLib(brim, core);
      LinkStaticLib(brim, lua);
      LinkStaticLib(brim, toml);
      LinkSystemLibraries(brim, "dwmapi", "user32", "gdi32", "shell32", "advapi32", "ole32", "oleaut32", "psapi", "iphlpapi", "powrprof", "d3d11", "dxgi", "d2d1", "dwrite", "dcomp", "imm32", "dxguid", "uuid", "shcore", mode.winrt, mode.winrt_strings);
      InstallExecutable(brim);

      Executable client = CreateExecutable((ExecutableOptions){
          .output = "brimc", .target = mode.target, .flags = join(C_FLAGS, mode.flags),
          .linkerFlags = release ? "-Wl,--gc-sections -s" : ""});
      AddIncludePaths(client, "./src");
      AddFile(client, "./src/client/brimc.c");
      LinkStaticLib(client, core);
      LinkSystemLibraries(client, "shell32", "advapi32");
      InstallExecutable(client);
    }
  }
  EndBuild();
  return result == 0 ? 0 : 1;
}
