#pragma once
#include <cstdint>

class AntiDebug {
public:
    bool Check();

    void CacheTextHash();

private:
    bool CheckPebBeingDebugged();
    bool CheckDebugPort();
    bool CheckDebugObjectHandle();
    bool CheckHardwareBreakpoints();
    bool CheckRdtsc();
    bool CheckNtGlobalFlag();
    bool CheckTextIntegrity();

    uint32_t m_textHash = 0;
    void*    m_textBase = nullptr;
    size_t   m_textSize = 0;
};
