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

#include <algorithm>
#include <exception>
#include <list>

#include "core/Observer.h"
#include "core/Subject.h"

typedef std::list<Observer*> ObserverList;

Subject::Subject()
{
    locksCountM = 0;
    needsNotifyObjectsM = false;
}

Subject::~Subject()
{
    detachAllObservers();
}

void Subject::attachObserver(Observer* observer, bool callUpdate)
{
    if (observer && observerIndexM.find(observer) == observerIndexM.end())
    {
        observer->addSubject(this);
        observersM.push_back(observer);
        auto it = observersM.end();
        --it;
        observerIndexM.emplace(observer, it);
        if (callUpdate)
            observer->doUpdate(this);
    }
}

void Subject::detachObserver(Observer* observer)
{
    if (!observer)
        return;

    observer->removeSubject(this);
    auto idxIt = observerIndexM.find(observer);
    if (idxIt != observerIndexM.end())
    {
        observersM.erase(idxIt->second);
        observerIndexM.erase(idxIt);
    }
}

void Subject::detachAllObservers()
{
    std::vector<Observer*> orig(observersM.begin(), observersM.end());
    // make sure there are no reentrancy problems
    // loop over the items in the original snapshot, but ignore all observers
    // which have already been removed from the subject
    for (Observer* obs : orig)
    {
        if (isObservedBy(obs))
            obs->removeSubject(this);
    }
    observersM.clear();
    observerIndexM.clear();
}

bool Subject::isObservedBy(Observer* observer) const
{
    return observerIndexM.find(observer) != observerIndexM.end();
}

void Subject::notifyObservers()
{
    if (isLocked())
        needsNotifyObjectsM = true;
    else
    {
        std::vector<Observer*> orig(observersM.begin(), observersM.end());
        // make sure there are no reentrancy problems
        // loop over the items in the original snapshot, but ignore all observers
        // which have already been removed from the subject
        for (Observer* obs : orig)
        {
            if (isObservedBy(obs))
                obs->doUpdate(this);
        }
        needsNotifyObjectsM = false;
    }
}

void Subject::lockSubject()
{
    if (!isLocked())
        lockedChanged(true);
    ++locksCountM;
}

void Subject::unlockSubject()
{
    if (isLocked())
    {
        --locksCountM;
        if (!isLocked())
        {
            lockedChanged(false);
            if (needsNotifyObjectsM && std::uncaught_exceptions() == 0)
                notifyObservers();
        }
    }
}

void Subject::lockedChanged(bool /*locked*/)
{
}

unsigned int Subject::getLockCount()
{
    return locksCountM;
}

bool Subject::isLocked()
{
    return locksCountM > 0;
}

SubjectLocker::SubjectLocker(Subject* subject)
{
    subjectM = 0;
    setSubject(subject);
}

SubjectLocker::~SubjectLocker()
{
    try
    {
        setSubject(0);
    }
    catch (...)
    {
        // Do not let exceptions escape from destructor (causes std::terminate)
    }
}

void SubjectLocker::setSubject(Subject* subject)
{
    if (subject != subjectM)
    {
        if (subjectM)
            subjectM->unlockSubject();
        subjectM = subject;
        if (subjectM)
            subjectM->lockSubject();
    }
}

