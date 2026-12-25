// Draws the computer with a pipe to every device, as thick as the connection is fast.
#pragma once
#include "judge.h"
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

struct View {
    D2D1_SIZE_F size{};            // of the window, in device independent pixels
    float scroll = 0;
    bool dark = false;
    bool watching = false;         // state of the switch at the bottom
    bool reading = false;          // the first look isn't finished
};

class Picture {
public:
    static constexpr float FOOTER = 52;
    explicit Picture(IDWriteFactory& write);
    /** Returns the height of all the rows, so that the window knows how far it can scroll. */
    float draw(ID2D1RenderTarget& target, const Computer& computer, const View& view);

private:
    using Text = Microsoft::WRL::ComPtr<IDWriteTextLayout>;
    Text text(const std::wstring& s, IDWriteTextFormat* format, float width) const;

    IDWriteFactory& write_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_, name_, body_, small_;
};
