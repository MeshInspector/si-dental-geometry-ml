#include "BusyBlock.h"
#ifdef _WIN32
#include "windows.h"
#endif

namespace
{
void SetBusyCursor(bool isBusy)
{
    (void)isBusy;
#ifdef _WIN32
#ifndef EMSCRIPTEN
    static HCURSOR busyCursor = LoadCursor(NULL, IDC_WAIT); // Windows "busy" cursor
    static HCURSOR defaultCursor = LoadCursor(NULL, IDC_ARROW);
    SetCursor(isBusy ? busyCursor : defaultCursor);
#endif // !EMSCRIPTEN
#endif // _WIN32
}
}

BusyBlock::BusyBlock()
{
    SetBusyCursor(true);
}

BusyBlock::~BusyBlock()
{
    SetBusyCursor(false);
}