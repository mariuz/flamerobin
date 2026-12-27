/*
  Copyright (c) 2004-2025 The FlameRobin Development Team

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

// Regression tests for GitHub issue #436:
// "Fatal Error when Dropping a Trigger"
//
// Root cause: DBHTreeItemData (a Subject observer) holds a raw MetadataItem*
// pointer (observedItemM).  When a trigger is dropped via SQL the collection
// erases its shared_ptr, destroying the MetadataItem.  Subject::~Subject()
// calls detachAllObservers() -> Observer::removeSubject() ->
// subjectRemoved(subject).  Because DBHTreeItemData does not override
// subjectRemoved(), observedItemM is never cleared.  A subsequent call to
// getSelectedMetadataItem() returns that dangling pointer, and calling
// getDatabase() on it crashes the application.
//
// These tests verify the Observer/Subject contract that makes a safe fix
// possible: subjectRemoved() IS called whenever the subject is either
// explicitly detached or destroyed, giving observers a chance to clear
// any raw pointer they hold to it.

#include <iostream>
#include <memory>
#include <vector>

// For compilers that support precompilation, includes "wx/wx.h".
#include "wx/wxprec.h"

// for all others, include the necessary headers (this file is usually all you
// need because it includes almost all "standard" wxWindows headers
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include "core/Observer.h"
#include "core/Subject.h"

namespace
{

static bool check(bool condition, const char* testName)
{
    if (condition)
        return true;
    std::cerr << testName << " failed.\n";
    return false;
}

// Minimal concrete Subject used by the tests.
class TestSubject : public Subject
{
};

// Observer that mirrors the FIXED behaviour that DBHTreeItemData should
// implement: it clears its raw pointer inside subjectRemoved() so that
// the pointer is never left dangling after the Subject is destroyed.
class SafeObserver : public Observer
{
public:
    Subject* rawPtrM;
    Subject* lastUpdatedSubjectM;
    int updateCallCount;
    int subjectRemovedCallCount;

    SafeObserver()
        : rawPtrM(nullptr), lastUpdatedSubjectM(nullptr),
          updateCallCount(0), subjectRemovedCallCount(0)
    {
    }

    void observeSubject(Subject* s)
    {
        if (rawPtrM != s)
        {
            if (rawPtrM)
                rawPtrM->detachObserver(this);
            rawPtrM = s;
            if (rawPtrM)
                rawPtrM->attachObserver(this, false);
        }
    }

protected:
    virtual void update(Subject* subject) override
    {
        lastUpdatedSubjectM = subject;
        ++updateCallCount;
    }

    // Correctly clears the raw pointer when the subject is removed/destroyed.
    // This is the fix for issue #436.
    virtual void subjectRemoved(Subject*) override
    {
        rawPtrM = nullptr;
        ++subjectRemovedCallCount;
    }
};

} // namespace

int main()
{
    bool ok = true;

    // Test 1: notifyObservers() calls update() on attached observers.
    {
        TestSubject subject;
        SafeObserver obs;
        obs.observeSubject(&subject);

        subject.notifyObservers();

        ok = check(obs.updateCallCount == 1,
            "notifyObservers calls update()") && ok;
    }

    // Test 2: subjectRemoved() is called when Subject::detachObserver() is
    // invoked explicitly – the pointer should be cleared afterwards.
    {
        TestSubject subject;
        SafeObserver obs;
        obs.observeSubject(&subject);

        ok = check(obs.rawPtrM != nullptr,
            "explicit detach: ptr set before detach") && ok;

        subject.detachObserver(&obs);

        ok = check(obs.subjectRemovedCallCount == 1,
            "explicit detach: subjectRemoved() called") && ok;
        ok = check(obs.rawPtrM == nullptr,
            "explicit detach: ptr cleared") && ok;
    }

    // Test 3: subjectRemoved() is called when the Subject is DESTROYED –
    // regression for issue #436.
    //
    // When a trigger is dropped the MetadataCollection erases its shared_ptr,
    // which destroys the MetadataItem (Subject).  Subject::~Subject() calls
    // detachAllObservers(), which in turn calls subjectRemoved() on every
    // attached observer.  An observer that overrides subjectRemoved() and
    // clears its raw pointer avoids the dangling-pointer crash.
    {
        SafeObserver obs;

        {
            TestSubject subject;
            obs.observeSubject(&subject);

            ok = check(obs.rawPtrM != nullptr,
                "issue #436: ptr set while subject alive") && ok;

            // subject goes out of scope here and is destroyed
        }

        ok = check(obs.subjectRemovedCallCount == 1,
            "issue #436: subjectRemoved() called on subject destruction") && ok;
        ok = check(obs.rawPtrM == nullptr,
            "issue #436: ptr cleared when subject destroyed") && ok;
    }

    // Test 4: Detaching an observer that was never attached is a no-op and
    // does not call subjectRemoved().
    {
        TestSubject subject;
        SafeObserver obs;
        subject.detachObserver(&obs);   // never attached

        ok = check(obs.subjectRemovedCallCount == 0,
            "detach unattached observer: subjectRemoved() not called") && ok;
    }

    // Test 5: A single observer can be attached to multiple subjects; each
    // destruction independently calls subjectRemoved().
    {
        SafeObserver obs;
        {
            TestSubject s1;
            TestSubject s2;
            s1.attachObserver(&obs, false);
            s2.attachObserver(&obs, false);
        }
        // Both subjects destroyed at the closing brace above.
        // subjectRemoved() must have been called once per subject.
        ok = check(obs.subjectRemovedCallCount == 2,
            "two subjects: subjectRemoved() called for each") && ok;
    }

    // Test 6: Observer::update(Subject*) receives the notifying Subject*
    // from both attachObserver(..., true) and notifyObservers().
    {
        TestSubject s1;
        TestSubject s2;
        SafeObserver obs;

        s1.attachObserver(&obs, true);
        ok = check(obs.updateCallCount == 1 && obs.lastUpdatedSubjectM == &s1,
            "attachObserver(true) passes s1 to update(Subject*)") && ok;

        s2.attachObserver(&obs, false);
        s2.notifyObservers();
        ok = check(obs.updateCallCount == 2 && obs.lastUpdatedSubjectM == &s2,
            "notifyObservers() passes s2 to update(Subject*)") && ok;

        s1.notifyObservers();
        ok = check(obs.updateCallCount == 3 && obs.lastUpdatedSubjectM == &s1,
            "notifyObservers() passes s1 to update(Subject*)") && ok;
    }

    // Test 7: O(1) indexed observer attach/notify/detach preserves notification
    // order, handles self-detaching observers during notifyObservers(), and
    // scales linearly across thousands of observers (Tier 2 #8).
    {
        TestSubject subject;
        std::vector<int> order;

        class OrderedObserver : public Observer
        {
        public:
            int idM;
            std::vector<int>& orderM;
            bool selfDetachM;
            OrderedObserver(int id, std::vector<int>& order, bool selfDetach = false)
                : idM(id), orderM(order), selfDetachM(selfDetach) {}
        protected:
            void update(Subject* s) override
            {
                orderM.push_back(idM);
                if (selfDetachM && s)
                    s->detachObserver(this);
            }
        };

        OrderedObserver o1(1, order, false);
        OrderedObserver o2(2, order, true);
        OrderedObserver o3(3, order, false);
        subject.attachObserver(&o1, false);
        subject.attachObserver(&o2, false);
        subject.attachObserver(&o3, false);
        // Duplicate attach must be a no-op
        subject.attachObserver(&o2, false);

        subject.notifyObservers();
        ok = check(order.size() == 3 && order[0] == 1 && order[1] == 2 && order[2] == 3,
            "notifyObservers preserves exact attach order") && ok;

        order.clear();
        subject.notifyObservers();
        ok = check(order.size() == 2 && order[0] == 1 && order[1] == 3,
            "self-detaching observer is removed cleanly and skipped on next notify") && ok;

        subject.detachObserver(&o1);
        subject.detachObserver(&o3);

        // Scale test with 5,000 observers
        constexpr int kCount = 5000;
        std::vector<std::unique_ptr<SafeObserver>> many;
        many.reserve(kCount);
        for (int i = 0; i < kCount; ++i)
        {
            auto o = std::make_unique<SafeObserver>();
            subject.attachObserver(o.get(), false);
            many.push_back(std::move(o));
        }
        subject.notifyObservers();
        bool allNotified = true;
        for (const auto& o : many)
        {
            if (o->updateCallCount != 1)
            {
                allNotified = false;
                break;
            }
        }
        ok = check(allNotified, "5,000 observers all notified cleanly") && ok;

        for (int i = 0; i < kCount; i += 2)
            subject.detachObserver(many[static_cast<size_t>(i)].get());
        subject.notifyObservers();
        ok = check(many[0]->updateCallCount == 1 && many[1]->updateCallCount == 2
            && many[kCount - 1]->updateCallCount == 2,
            "detaching half of 5,000 observers leaves remaining half intact") && ok;
    }

    return ok ? 0 : 1;
}
