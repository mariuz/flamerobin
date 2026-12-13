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

// Checks that the Firebird client knows the names of the time zones. It needs
// the ICU libraries for this, which it loads at run time. If it doesn't find
// them it returns GMT* for every named time zone. No server is needed.
//
// The path of a client library can be given as argument, for example of the
// one in flamerobin.app, otherwise the linked one is tested.

#include <iostream>
#include <string>

#include "engine/db/DatabaseFactory.h"

namespace
{
bool checkName(const fr::IDatabasePtr& db, int id, const std::string& expected)
{
    const std::string name = db->getTimezoneName(id);
    const bool ok = name == expected;
    std::cout << (ok ? "  PASSED: " : "  FAILED: ") << "time zone " << id
        << " is " << expected;
    if (!ok)
        std::cout << ", but the client returned \"" << name << "\"";
    std::cout << "\n";
    return ok;
}
} // namespace

int main(int argc, char** argv)
{
    bool ok = false;
    try
    {
        fr::IDatabasePtr db = fr::DatabaseFactory::createDatabase(
            fr::DatabaseBackend::FbCpp);
        if (argc > 1)
            db->setClientLibrary(argv[1]);
        ok = checkName(db, 1439 + 120, "+02:00");
        ok = checkName(db, 65089, "Europe/Brussels") && ok;
    }
    catch (const std::exception& e)
    {
        std::cout << "  FAILED: " << e.what() << "\n";
    }
    return ok ? 0 : 1;
}
