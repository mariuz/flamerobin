/*
  Copyright (c) 2004-2022 The FlameRobin Development Team

  Permission is hereby granted, free of charge, to any person obtaining
  a copy of this software and associated documentation files (the
  "Software"), to deal in the Software without restriction, including
  without limitation the rights to use, copy, modify, merge, publish,
  distribute, sublicense, and/or sell copies of the Software, and to
  permit persons to whom the Software is furnished to do so, subject to
  the following conditions:

  The above copyright notice and this permission notice shall be included
  in all copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
  EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
  MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
  IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
  CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
  TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
  SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*/

// A frame that was closed stays until wx deletes it at the next idle time.
// Until then it must not be closed again, for example by the main window
// when FlameRobin quits, which ran doBeforeDestroy() a second time.

#include <cstdlib>
#include <iostream>
#include <vector>

#include <wx/wx.h>
#include <wx/filename.h>

#include "config/Config.h"
#include "gui/BaseFrame.h"

namespace
{
bool check(bool condition, const char* testName)
{
    std::cout << (condition ? "  PASSED: " : "  FAILED: ") << testName
        << std::endl;
    return condition;
}

class TestFrame: public BaseFrame
{
public:
    int canCloseCalls = 0;
    int beforeDestroyCalls = 0;

    explicit TestFrame(const wxString& id)
        : BaseFrame(nullptr, wxID_ANY, "test")
    {
        setIdString(this, id);
    }

    static BaseFrame* find(const wxString& id)
    {
        return frameFromIdString(id);
    }

protected:
    virtual bool doCanClose() override
    {
        ++canCloseCalls;
        return true;
    }
    virtual void doBeforeDestroy() override
    {
        ++beforeDestroyCalls;
    }
};

bool contains(const std::vector<BaseFrame*>& frames, BaseFrame* frame)
{
    for (BaseFrame* f : frames)
    {
        if (f == frame)
            return true;
    }
    return false;
}

bool testClosedFrame()
{
    bool ok = true;
    // another frame stays shown, as the main window does
    TestFrame* other = new TestFrame("other");
    other->wxFrame::Show();
    TestFrame* frame = new TestFrame("closed");
    frame->wxFrame::Show();

    ok = check(contains(BaseFrame::getFrames(), frame) && !frame->isDestroyed(),
        "an open frame is in getFrames()") && ok;

    frame->Close();
    ok = check(frame->beforeDestroyCalls == 1 && frame->isDestroyed(),
        "closing runs doBeforeDestroy() once") && ok;
    ok = check(!contains(BaseFrame::getFrames(), frame),
        "a closed frame is no longer in getFrames()") && ok;
    ok = check(TestFrame::find("closed") == nullptr,
        "frameFromIdString() doesn't find a closed frame") && ok;
    ok = check(TestFrame::find("other") == other,
        "frameFromIdString() finds an open frame") && ok;

    // as MainFrame::doCanClose() did for every frame in getFrames()
    bool closed = frame->Close();
    ok = check(closed && frame->canCloseCalls == 1
        && frame->beforeDestroyCalls == 1,
        "closing a closed frame again does nothing") && ok;

    other->Close(true);
    ok = check(other->beforeDestroyCalls == 1 && BaseFrame::getFrames().empty(),
        "no frame is left in getFrames()") && ok;

    // let wx delete both frames
    wxTheApp->ProcessIdle();
    return ok;
}

bool hasDisplay()
{
#ifdef __WXGTK__
    const char* x11 = std::getenv("DISPLAY");
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    return (x11 && *x11) || (wayland && *wayland);
#else
    return true;
#endif
}
} // namespace

int main(int argc, char** argv)
{
    if (!hasDisplay())
    {
        std::cout << "  SKIPPED: no display, frames can't be created\n";
        return 0;
    }
    wxApp::SetInstance(new wxApp());
    if (!wxEntryStart(argc, argv))
    {
        std::cerr << "Failed to initialize the GUI.\n";
        return 1;
    }

    bool ok = true;
    // don't touch the settings of the user
    const wxString fileName(wxFileName::CreateTempFileName("fr_baseframe"));
    config().setConfigFileName(wxFileName(fileName));
    ok = testClosedFrame() && ok;
    wxRemoveFile(fileName);

    wxEntryCleanup();
    return ok ? 0 : 1;
}
