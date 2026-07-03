#include "input_manager.h"
#include <chrono>

InputManager::InputManager()
    : m_rng(static_cast<unsigned>(
          std::chrono::high_resolution_clock::now().time_since_epoch().count())),
      m_dist(m_minDelay, m_maxDelay) {}

void InputManager::SetHumanization(int minDelayMs, int maxDelayMs) {
    m_minDelay = minDelayMs;
    m_maxDelay = maxDelayMs;
    m_dist = std::uniform_int_distribution<int>(m_minDelay, m_maxDelay);
}

int InputManager::Jitter() {
    return m_dist(m_rng);
}

void InputManager::SendSingle(INPUT& inp) {
    std::lock_guard<std::mutex> lock(m_sendMtx);
    SendInput(1, &inp, sizeof(INPUT));
}

void InputManager::KeyDown(WORD vkCode) {
    INPUT inp{};
    inp.type = INPUT_KEYBOARD;
    inp.ki.wVk = vkCode;
    inp.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vkCode, MAPVK_VK_TO_VSC));
    inp.ki.dwFlags = 0;
    SendSingle(inp);
}

void InputManager::KeyUp(WORD vkCode) {
    INPUT inp{};
    inp.type = INPUT_KEYBOARD;
    inp.ki.wVk = vkCode;
    inp.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vkCode, MAPVK_VK_TO_VSC));
    inp.ki.dwFlags = KEYEVENTF_KEYUP;
    SendSingle(inp);
}

void InputManager::KeyPress(WORD vkCode) {
    KeyDown(vkCode);
    Sleep(Jitter());
    KeyUp(vkCode);
}

void InputManager::MouseClick(int button) {
    INPUT down{};
    down.type = INPUT_MOUSE;
    INPUT up{};
    up.type = INPUT_MOUSE;

    switch (button) {
    case 0:
        down.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        up.mi.dwFlags   = MOUSEEVENTF_LEFTUP;
        break;
    case 1:
        down.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
        up.mi.dwFlags   = MOUSEEVENTF_RIGHTUP;
        break;
    case 2:
        down.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN;
        up.mi.dwFlags   = MOUSEEVENTF_MIDDLEUP;
        break;
    default:
        return;
    }

    SendSingle(down);
    Sleep(Jitter());
    SendSingle(up);
}

void InputManager::MouseMove(int dx, int dy) {
    INPUT inp{};
    inp.type = INPUT_MOUSE;
    inp.mi.dx = dx;
    inp.mi.dy = dy;
    inp.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendSingle(inp);
}

void InputManager::TypeString(const std::string& text) {
    for (char c : text) {
        SHORT vk = VkKeyScanA(c);
        if (vk == -1) continue;

        WORD code = LOBYTE(vk);
        bool shift = (HIBYTE(vk) & 1) != 0;

        if (shift) KeyDown(VK_SHIFT);
        KeyPress(code);
        if (shift) KeyUp(VK_SHIFT);

        Sleep(Jitter());
    }
}
