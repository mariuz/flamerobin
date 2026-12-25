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

#ifndef FR_EMBEDDEDCONTENTS_H
#define FR_EMBEDDEDCONTENTS_H

#include <wx/frame.h>
#include <wx/panel.h>

// The contents of a frame that can be shown in the main window instead
// (discussion #841): a tab for an SQL editor, a pane for property pages.
// The frame itself is hidden then and its contents get another parent, but
// the events of its controls still have to reach the frame, as they did when
// it was the parent.
class EmbeddedContents: public wxPanel
{
public:
    explicit EmbeddedContents(wxFrame* owner)
        : wxPanel(owner, wxID_ANY, wxDefaultPosition, wxDefaultSize,
            wxTAB_TRAVERSAL), ownerM(owner)
    {
        Bind(wxEVT_IDLE, &EmbeddedContents::OnIdle, this);
    }

    wxFrame* getOwnerFrame() const { return ownerM; }
    bool isEmbedded() const { return GetParent() != ownerM; }

    // The contents that contain the window, or nullptr
    static EmbeddedContents* fromWindow(wxWindow* window)
    {
        for (; window; window = window->GetParent())
        {
            if (EmbeddedContents* c = dynamic_cast<EmbeddedContents*>(window))
                return c;
            if (window->IsTopLevel())
                break;
        }
        return nullptr;
    }

protected:
    virtual bool TryAfter(wxEvent& event) override
    {
        if (!isEmbedded() || !event.ShouldPropagate())
            return wxPanel::TryAfter(event);

        // the frame is a top-level window, so events didn't go further
        // than the frame before, except for the focus change, which the
        // main window needs to update the menu bar
        bool handled;
        {
            wxPropagateOnce once(event, this);
            handled = ownerM->GetEventHandler()->ProcessEventLocally(event);
        }
        if (event.GetEventType() == wxEVT_CHILD_FOCUS)
            return wxPanel::TryAfter(event);
        return handled;
    }

private:
    wxFrame* ownerM;

    void OnIdle(wxIdleEvent& event)
    {
        // the hidden frame may not get idle events
        if (isEmbedded())
        {
            wxIdleEvent idle;
            idle.SetEventObject(ownerM);
            ownerM->GetEventHandler()->ProcessEventLocally(idle);
        }
        event.Skip();
    }
};

#endif // FR_EMBEDDEDCONTENTS_H
