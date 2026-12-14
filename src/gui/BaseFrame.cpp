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

// For compilers that support precompilation, includes "wx/wx.h".
#include "wx/wxprec.h"

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include "wx/display.h"

#if defined(__WXMSW__)
    #include "wx/msw/wrapwin.h" // for "windows.h"
#endif

#include "config/Config.h"
#include "gui/BaseFrame.h"

BaseFrame::FrameIdMap BaseFrame::frameIdsM;

BaseFrame::BaseFrame(wxWindow* parent, int id, const wxString& title,
        const wxPoint& pos, const wxSize& size, long style,
        const wxString& name)
    : wxFrame(parent, id, title, pos, size, style, name), maximizedM(false)
{
    frameIdsM.insert(FrameIdPair(this, wxEmptyString));

    Connect(wxEVT_CLOSE_WINDOW, wxCloseEventHandler(BaseFrame::OnClose));
}

BaseFrame::~BaseFrame()
{
    frameIdsM.erase(this);
}

bool BaseFrame::Show(bool show)
{
    bool firstTime = show && !IsShown();
    if (firstTime)
         readConfigSettings();
    bool ret = wxFrame::Show(show);
    if (firstTime && maximizedM)
        Maximize();
    return ret;
}

bool BaseFrame::Destroy()
{
    if (isDestroyed())
        return wxFrame::Destroy();
    writeConfigSettings();
    // wx deletes the frame at the next idle time; until then it must not be
    // closed again, saved again or found by getFrames() or frameFromIdString()
    frameIdsM.erase(this);
    return wxFrame::Destroy();
}

bool BaseFrame::isDestroyed() const
{
    return frameIdsM.find(const_cast<BaseFrame*>(this)) == frameIdsM.end();
}

bool BaseFrame::canClose()
{
    return doCanClose();
}

bool BaseFrame::doCanClose()
{
    return true;
}

void BaseFrame::doBeforeDestroy()
{
}

void BaseFrame::readConfigSettings()
{
    // load position and size from config; it values are not set, they will be untouched
    wxRect rcDefault = getDefaultRect();
    wxRect rc = rcDefault;
    bool enabled = false;
    maximizedM = false;
    if (config().get("FrameStorage", true))
    {
        wxString itemPrefix = getStorageName();
        if (!itemPrefix.empty())
        {
            config().getValue(itemPrefix + Config::pathSeparator + "maximized", maximizedM);
            config().getValue(itemPrefix + Config::pathSeparator + "x", rc.x);
            config().getValue(itemPrefix + Config::pathSeparator + "y", rc.y);
            config().getValue(itemPrefix + Config::pathSeparator + "width", rc.width);
            config().getValue(itemPrefix + Config::pathSeparator + "height", rc.height);
            doReadConfigSettings(itemPrefix);
        }
    }

    // Ensure a minimum sensible size to prevent starting "minimized" or invisible
    if (rc.width < 100) rc.width = rcDefault.width > 0 ? rcDefault.width : 360;
    if (rc.height < 100) rc.height = rcDefault.height > 0 ? rcDefault.height : 480;

    // check whether rect intersects at least one monitor rect
    // otherwise (for example because monitor is not attached any more
    // or a remote desktop connection is active) use the default size and position
    for (unsigned i = 0; i < wxDisplay::GetCount(); ++i)
    {
        wxDisplay dsp(i);
        if (dsp.IsOk() && rc.Intersects(dsp.GetClientArea()))
        {
            wxRect ca = dsp.GetClientArea();
            if (rc.y < ca.y)
                rc.y = ca.y;
            if (rc.x + rc.width < ca.x + 50)
                rc.x = ca.x;
            if (rc.x > ca.GetRight() - 50)
                rc.x = ca.GetRight() - rc.width;
            if (rc.y > ca.GetBottom() - 50)
                rc.y = ca.GetBottom() - rc.height;

            SetSize(rc);
            return;
        }
    }
    if (rc.width > 0 && rc.height > 0)
    {
        SetSize(rc.width, rc.height);
        Centre();
    }
    else
        SetSize(rcDefault);
}
void BaseFrame::doReadConfigSettings(const wxString& WXUNUSED(prefix))
{
}

void BaseFrame::writeConfigSettings() const
{
    // wxFileConfig::Flush() should only be called once
    SubjectLocker locker(&config());

    // propagate call to children frames.
    const wxWindowList& children = GetChildren();
    for (wxWindowList::const_iterator it = children.begin();
        it != children.end(); ++it)
    {
        BaseFrame *f = dynamic_cast<BaseFrame *>(*it);
        if (f && !f->isDestroyed())
            f->writeConfigSettings();
    }

    if (config().get("FrameStorage", true) && !IsIconized())    // don't save for minimized windows
    {
        // save window position and size to config.
        wxString itemPrefix = getStorageName();
        if (!itemPrefix.empty())
        {
            wxRect r = GetRect();
            // TODO: move this to a better place when source is refactored
#ifdef __WIN32__
            WINDOWPLACEMENT wp;
            wp.length = sizeof(WINDOWPLACEMENT);
            if (::GetWindowPlacement((HWND)GetHandle(), &wp) && IsMaximized())
            {
                r.SetLeft(wp.rcNormalPosition.left);
                r.SetTop(wp.rcNormalPosition.top);
                r.SetRight(wp.rcNormalPosition.right);
                r.SetBottom(wp.rcNormalPosition.bottom);
            }
#endif
            config().setValue(itemPrefix + Config::pathSeparator + "maximized", IsMaximized());
            config().setValue(itemPrefix + Config::pathSeparator + "x", r.x);
            config().setValue(itemPrefix + Config::pathSeparator + "y", r.y);
            config().setValue(itemPrefix + Config::pathSeparator + "width", r.width);
            config().setValue(itemPrefix + Config::pathSeparator + "height", r.height);
            doWriteConfigSettings(itemPrefix);
        }
    }
}

void BaseFrame::doWriteConfigSettings(const wxString& WXUNUSED(prefix)) const
{
}

const wxString BaseFrame::getName() const
{
    // Couldn't find a reliable (meaning supportable and cross-platform) way
    // to use the class name here, so every derived frame needs to override getName()
    // if it needs to use features that depend on it.
    return "";
}

const wxString BaseFrame::getStorageName() const
{
    return getName();
}

const wxRect BaseFrame::getDefaultRect() const
{
    return wxRect(wxDefaultPosition, wxDefaultSize);
}

/* static */
void BaseFrame::setIdString(BaseFrame* frame, const wxString& id)
{
    FrameIdMap::iterator it = frameIdsM.find(frame);
    if (it != frameIdsM.end())
        (*it).second = id;
}

/* static */
BaseFrame* BaseFrame::frameFromIdString(const wxString& id)
{
    if (!id.empty())
    {
        FrameIdMap::iterator it;
        for (it = frameIdsM.begin(); it != frameIdsM.end(); it++)
        {
            if ((*it).second == id)
                return (*it).first;
        }
    }
    return 0;
}

/* static */
std::vector<BaseFrame*> BaseFrame::getFrames()
{
    std::vector<BaseFrame*> frames;
    FrameIdMap::iterator it;
    for (it = frameIdsM.begin(); it != frameIdsM.end(); it++)
        frames.push_back((*it).first);
    return frames;
}

/* static */
void BaseFrame::saveAllFrameSettings()
{
    // Take a snapshot of the frame list to avoid iterator invalidation.
    // Wrap in a SubjectLocker so that all setValue() calls are batched and
    // config is flushed only once at the end of the scope.
    SubjectLocker locker(&config());
    std::vector<BaseFrame*> frames = getFrames();
    for (std::vector<BaseFrame*>::iterator it = frames.begin();
        it != frames.end(); ++it)
    {
        // Check the frame is still registered (could have been destroyed
        // concurrently) before saving its settings.
        if (frameIdsM.find(*it) != frameIdsM.end())
            (*it)->writeConfigSettings();
    }
}

// event handling
void BaseFrame::OnClose(wxCloseEvent& event)
{
    // already closed, wx deletes it soon: asking again whether it can close
    // would show its questions again, and doBeforeDestroy() would run twice
    if (isDestroyed())
        return;
    if (event.CanVeto() && !doCanClose())
    {
        event.Veto();
        return;
    }
    doBeforeDestroy();
    Destroy();
}

