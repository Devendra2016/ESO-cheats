#pragma once
#include <windows.h>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace keen {

class ProcessHandle {
public:
    ProcessHandle() = default;
    ~ProcessHandle();

    ProcessHandle(const ProcessHandle&) = delete;
    ProcessHandle& operator=(const ProcessHandle&) = delete;
    ProcessHandle(ProcessHandle&& other) noexcept;
    ProcessHandle& operator=(ProcessHandle&& other) noexcept;

    bool Attach(const wchar_t* processName);
    void Detach();

    template<typename T>
    T Read(uintptr_t address) const {
        T value{};
        ReadBuffer(address, &value, sizeof(T));
        return value;
    }

    template<typename T>
    bool Write(uintptr_t address, const T& value) const {
        return WriteBuffer(address, &value, sizeof(T));
    }

    bool ReadBuffer(uintptr_t address, void* buffer, size_t size) const;
    bool WriteBuffer(uintptr_t address, const void* buffer, size_t size) const;

    uintptr_t ReadChain(uintptr_t base, std::initializer_list<uintptr_t> offsets) const;

    uintptr_t GetModuleBase(const wchar_t* moduleName) const;
    size_t    GetModuleSize(const wchar_t* moduleName) const;

    bool   IsValid() const;
    DWORD  GetPID() const { return pid_; }
    HANDLE GetHandle() const { return handle_; }

private:
    // Resolved at runtime — no IAT entries
    using FnNtReadVirtualMemory  = NTSTATUS(NTAPI*)(HANDLE, PVOID, PVOID, SIZE_T, PSIZE_T);
    using FnNtWriteVirtualMemory = NTSTATUS(NTAPI*)(HANDLE, PVOID, PVOID, SIZE_T, PSIZE_T);
    using FnNtQuerySystemInformation = NTSTATUS(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
    using FnNtQueryInformationProcess = NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);

    static FnNtReadVirtualMemory         pNtReadVirtualMemory;
    static FnNtWriteVirtualMemory        pNtWriteVirtualMemory;
    static FnNtQuerySystemInformation    pNtQuerySystemInformation;
    static FnNtQueryInformationProcess   pNtQueryInformationProcess;

    static bool ResolveNtApis();
    static bool apisResolved_;

    HANDLE handle_ = nullptr;
    DWORD  pid_    = 0;
};

} // namespace keen
