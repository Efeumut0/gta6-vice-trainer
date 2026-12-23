// Loads only the test fixture. The game and the host's normal entry point are not started.
#include "../src/host.cpp"
#include <cstdio>
#include <fstream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}
}

int wmain(int argc, wchar_t** argv) {
    require(argc == 2, "Specify the path to host_reload_fixture.dll");
    require(MH_Initialize() == MH_OK, "MinHook fixture initialization failed");
    const auto directory = std::filesystem::temp_directory_path() /
        (L"vice-trainer-reload-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    std::filesystem::create_directory(directory);
    const auto plain = directory / L"plain.dll";
    const auto hooked = directory / L"hooked.dll";
    const auto faulted = directory / L"faulted.dll";
    for (const auto& path : {plain, hooked, faulted})
        std::filesystem::copy_file(argv[1], path);

    SetEnvironmentVariableW(L"VICE_TRAINER_TEST_MODE", nullptr);
    LoadedMod initial;
    require(load_mod(plain, &initial) && initial.enabled, "Initial mod did not start");
    mods.push_back(std::move(initial));

    SetEnvironmentVariableW(L"VICE_TRAINER_TEST_MODE", L"invalid");
    LoadedMod invalid;
    require(!load_mod(plain, &invalid), "A DLL without a valid descriptor was loaded");

    SetEnvironmentVariableW(L"VICE_TRAINER_TEST_MODE", L"fault");
    LoadedMod disabled;
    require(load_mod(faulted, &disabled) && !disabled.enabled,
        "Faulting on_load did not disable the fixture");
    FreeLibrary(disabled.module); // This fixture owns no asynchronous work.

    SetEnvironmentVariableW(L"VICE_TRAINER_TEST_MODE", L"hook");
    LoadedMod with_hook;
    require(load_mod(hooked, &with_hook) && with_hook.enabled && with_hook.hooks.size() == 1,
        "Expected the fixture detour to be registered with its owner");
    auto value = reinterpret_cast<int (*)(int)>(GetProcAddress(with_hook.module, "fixtureValue"));
    require(value && value(3) == 123, "Expected the synthetic function to be detoured");
    const auto hooked_module = with_hook.module;
    mods.push_back(std::move(with_hook));
    SetEnvironmentVariableW(L"VICE_TRAINER_TEST_MODE", nullptr);
    host::fault_mod(hooked_module);
    require(!mods.back().enabled && value(3) == 23, "Faulted mod kept its detour active");

    // No threads are executing the fixture, so the test can release the images.
    require(MH_RemoveHook(mods.back().hooks.front()) == MH_OK, "Fixture hook cleanup failed");
    for (const auto& mod : mods) FreeLibrary(mod.module);
    for (const auto& path : {plain, hooked, faulted}) std::filesystem::remove(path);
    std::filesystem::remove(directory);
    MH_Uninitialize();
    host::trace("event=test_trace value=Silah\nadı");
    flush_trace(true);
    std::ifstream trace_log(sdk_directory()/L"trainer-trace.log");
    const std::string event="pid="+std::to_string(GetCurrentProcessId())+" event=test_trace value=Silah adı";
    std::string line;
    while (std::getline(trace_log,line) && line.find(event)==std::string::npos) {}
    require(line.find(event)!=std::string::npos,"Trace did not persist a timestamped single-line UTF-8 event");
    std::puts("SDK DLL loading, invalid image, on_load fault, hooks and trace passed");
}
