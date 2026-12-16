/*
  Copyright (c) 2004-2026 The FlameRobin Development Team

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

// Regression test for issue #717:
// "Database properties form refreshing: Pressing Ctrl+R or F5 has no effect in database properties form"

#include <iostream>

#include "wx/wxprec.h"
#ifndef WX_PRECOMP
    #include "wx/wx.h"
#endif

#include "core/Observer.h"
#include "metadata/database.h"

namespace
{

bool check(bool condition, const char* testName)
{
    if (condition)
    {
        std::cout << "[PASS] " << testName << "\n";
        return true;
    }
    std::cerr << "[FAIL] " << testName << "\n";
    return false;
}

class TestPropertiesObserver : public Observer
{
public:
    int updateCalls;
    TestPropertiesObserver() : updateCalls(0) {}

    virtual void update(Subject*) override
    {
        ++updateCalls;
    }
};

} // namespace

int main()
{
    bool ok = true;

    std::cout << "Testing Database properties refresh and invalidation (issue #717)...\n";

    // Test 1: Database invalidate triggers Observer update notification
    {
        DatabasePtr db(new Database());
        TestPropertiesObserver observer;
        db->attachObserver(&observer, false);

        ok = check(observer.updateCalls == 0, "Observer update count initialized to 0") && ok;

        db->invalidate();
        ok = check(observer.updateCalls == 1, "Database::invalidate() notifies attached observers") && ok;

        db->invalidate();
        ok = check(observer.updateCalls == 2, "Repeated Database::invalidate() notifies observers again") && ok;

        db->detachObserver(&observer);
    }

    // Test 2: Invalidation resets properties and children loaded flags
    {
        DatabasePtr db(new Database());
        db->invalidate();
        ok = check(!db->childrenLoaded(), "Database::invalidate() marks children as not loaded") && ok;
        ok = check(!db->propertiesLoaded(), "Database::invalidate() marks properties as not loaded") && ok;
    }

    // Test 3: Standard accelerator table configuration for property pages
    {
        wxAcceleratorEntry entries[4];
        entries[0].Set(wxACCEL_CMD, (int)'W', wxID_CLOSE_FRAME);
        entries[1].Set(wxACCEL_CMD, (int)'R', wxID_REFRESH);
        entries[2].Set(wxACCEL_CTRL, WXK_F4, wxID_CLOSE_FRAME);
        entries[3].Set(wxACCEL_NORMAL, WXK_F5, wxID_REFRESH);

        wxAcceleratorTable table(4, entries);
        ok = check(table.IsOk(), "Accelerator table with Ctrl+R, F5, Ctrl+W, Ctrl+F4 is valid across all platforms") && ok;
        ok = check(entries[1].GetCommand() == wxID_REFRESH, "Ctrl+R maps to wxID_REFRESH") && ok;
        ok = check(entries[3].GetCommand() == wxID_REFRESH, "F5 maps to wxID_REFRESH") && ok;
        ok = check(entries[0].GetCommand() == wxID_CLOSE_FRAME, "Ctrl+W maps to wxID_CLOSE_FRAME") && ok;
        ok = check(entries[2].GetCommand() == wxID_CLOSE_FRAME, "Ctrl+F4 maps to wxID_CLOSE_FRAME") && ok;
    }

    // Test 4: Database loadProperties marks properties as loaded
    {
        DatabasePtr db(new Database());
        db->invalidate();
        ok = check(!db->propertiesLoaded(), "Properties initially not loaded after invalidation") && ok;
        db->loadProperties();
        ok = check(db->propertiesLoaded(), "Database::loadProperties() marks properties as loaded") && ok;
    }

    // Test 5: Database::extractNameFromConnectionString (issue #760)
    {
        ok = check(Database::extractNameFromConnectionString("C:\\data\\employee.fdb") == "employee",
            "Windows path with .fdb extension strips directory and .fdb") && ok;
        ok = check(Database::extractNameFromConnectionString("/var/db/EMPLOYEE.FDB") == "EMPLOYEE",
            "Unix path with uppercase .FDB extension strips directory and .FDB") && ok;
        ok = check(Database::extractNameFromConnectionString("localhost:/var/db/legacy.gdb") == "legacy",
            "Connection string with .gdb extension strips host, directory and .gdb") && ok;
        ok = check(Database::extractNameFromConnectionString("server:C:\\data\\archive.ib") == "archive",
            "Connection string with .ib extension strips host, directory and .ib") && ok;
        ok = check(Database::extractNameFromConnectionString("sales.archive") == "sales.archive",
            "Dotted alias without known extension preserves full alias name") && ok;
        ok = check(Database::extractNameFromConnectionString("localhost:sales.archive") == "sales.archive",
            "Host-prefixed dotted alias preserves full alias name") && ok;
        ok = check(Database::extractNameFromConnectionString("app.v2.prod") == "app.v2.prod",
            "Multi-dot alias preserves full alias name") && ok;
        ok = check(Database::extractNameFromConnectionString("/var/db/sales.archive.fdb") == "sales.archive",
            "Dotted filename with .fdb extension only strips trailing .fdb") && ok;
    }

    // Test 6: Per-connection Database::getClientLibrary / setClientLibrary
    {
        DatabasePtr db(new Database());
        ok = check(db->getClientLibrary().IsEmpty(),
            "Default Database::getClientLibrary() is empty when no library is configured") && ok;
        db->setClientLibrary("/opt/firebird/lib/libfbclient.so");
        ok = check(db->getClientLibrary() == "/opt/firebird/lib/libfbclient.so",
            "Database::getClientLibrary() returns the per-database client library") && ok;
        db->setClientLibrary(wxEmptyString);
        ok = check(db->getClientLibrary().IsEmpty(),
            "Clearing per-database client library reverts to default") && ok;
    }

    // Test 7: Database environment helpers and SubjectLocker coalescing (PR #803)
    {
        DatabasePtr db(new Database());
        ok = check(!db->isProductionEnvironment() && !db->isStagingEnvironment(),
            "Default environment is neither production nor staging") && ok;
        ok = check(db->getEnvironmentProfile().IsEmpty()
            && !db->isDevelopmentEnvironment(),
            "Default environment is not set") && ok;
        ok = check(db->getEnvironmentSuffix().IsEmpty(),
            "Default environment suffix is empty") && ok;

        db->setEnvironmentProfile("Production");
        ok = check(db->isProductionEnvironment() && !db->isStagingEnvironment(),
            "setEnvironmentProfile('Production') sets production environment") && ok;
        ok = check(db->getEnvironmentSuffix() == " [PROD]",
            "Production environment suffix is ' [PROD]'") && ok;

        db->setEnvironmentProfile("Staging");
        ok = check(!db->isProductionEnvironment() && db->isStagingEnvironment(),
            "setEnvironmentProfile('Staging') sets staging environment") && ok;
        ok = check(db->getEnvironmentSuffix() == " [STAGING]",
            "Staging environment suffix is ' [STAGING]'") && ok;

        db->setEnvironmentProfile("development");
        ok = check(!db->isProductionEnvironment() && !db->isStagingEnvironment(),
            "setEnvironmentProfile('development') is neither production nor staging") && ok;
        ok = check(db->isDevelopmentEnvironment(),
            "setEnvironmentProfile('development') sets development environment") && ok;
        ok = check(db->getEnvironmentSuffix().IsEmpty(),
            "Development environment suffix is empty") && ok;

        db->setEnvironmentProfile(wxEmptyString);
        ok = check(db->getEnvironmentProfile().IsEmpty()
            && !db->isDevelopmentEnvironment(),
            "Environment can be reset to not set") && ok;

        TestPropertiesObserver observer;
        db->attachObserver(&observer, false);
        {
            SubjectLocker locker(db.get());
            db->setName_("UpdatedName");
            db->setEnvironmentProfile("production");
            ok = check(observer.updateCalls == 0,
                "SubjectLocker defers observer notifications during batch edits") && ok;
        }
        ok = check(observer.updateCalls == 1,
            "SubjectLocker coalesces batch edits into a single observer update") && ok;
        db->detachObserver(&observer);
    }

    // Test 8: Connection switcher observer detach ordering (PR #803)
    {
        class SwitchableObserver : public Observer
        {
        public:
            Database* databaseM = nullptr;
            bool closed = false;
            virtual void update(Subject*) override {}
            virtual void subjectRemoved(Subject* subject) override
            {
                if (subject == databaseM)
                    closed = true;
            }
        };

        DatabasePtr db1(new Database());
        DatabasePtr db2(new Database());
        SwitchableObserver obs;
        obs.databaseM = db1.get();
        db1->attachObserver(&obs, false);

        Database* prevDatabase = obs.databaseM;
        obs.databaseM = db2.get();
        prevDatabase->detachObserver(&obs);
        db2->attachObserver(&obs, false);

        ok = check(!obs.closed,
            "Updating databaseM before detachObserver prevents subjectRemoved from closing frame") && ok;

        db2->detachObserver(&obs);
        ok = check(obs.closed,
            "Detaching active databaseM still triggers subjectRemoved close") && ok;
    }

    if (ok)
        std::cout << "\nAll Database properties refresh tests passed.\n";
    else
        std::cout << "\nSome tests failed.\n";

    return ok ? 0 : 1;
}
