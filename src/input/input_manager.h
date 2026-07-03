#pragma once
#include <windows.h>
#include <string>
#include <random>
#include <mutex>

class InputManager {
public:
    InputManager();

    void KeyPress(WORD vkCode);
    void KeyDown(WORD vkCode);
    void KeyUp(WORD vkCode);

    void MouseClick(int button); // 0=left, 1=right, 2=middle
    void MouseMove(int dx, int dy);

    void TypeString(const std::string& text);

    void SetHumanization(int minDelayMs, int maxDelayMs);

private:
    int Jitter();
    void SendSingle(INPUT& inp);

    int m_minDelay = 30;
    int m_maxDelay = 80;
    std::mt19937 m_rng;
    std::uniform_int_distribution<int> m_dist;
    std::mutex m_sendMtx;
};
