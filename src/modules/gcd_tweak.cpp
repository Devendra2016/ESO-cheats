#include "gcd_tweak.h"

void GCDTweak::Apply(ProcessHandle& proc, const FrameworkConfig& config) {
    if (m_patched) return;

    m_gcdAddress = config.addrGcdTimer;
    if (!m_gcdAddress) return;

    // Read current GCD value (typically 1000.0f ms)
    proc.Read(m_gcdAddress, m_originalGcd);

    if (m_originalGcd <= 0.0f) {
        m_gcdAddress = 0;
        return;
    }

    // Apply reduction with safety clamp
    float reduced = m_originalGcd - config.gcdReductionMs;

    // Server-side validation rejects GCD below ~950ms — clamp to that floor
    if (reduced < 950.0f) reduced = 950.0f;

    // Don't patch if reduction would be negligible or increase
    if (reduced >= m_originalGcd) return;

    proc.Write(m_gcdAddress, reduced);
    m_patched = true;
}

void GCDTweak::Restore(ProcessHandle& proc) {
    if (!m_patched || !m_gcdAddress) return;

    proc.Write(m_gcdAddress, m_originalGcd);
    m_patched = false;
    m_gcdAddress = 0;
    m_originalGcd = 0.0f;
}
