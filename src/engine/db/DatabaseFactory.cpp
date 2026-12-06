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

#include "engine/db/DatabaseFactory.h"
#include "engine/db/fbcpp/FbCppDatabase.h"
#include "engine/db/fbcpp/FbCppService.h"
#include <stdexcept>

namespace fr
{

DatabaseBackend DatabaseFactory::defaultBackendM = DatabaseBackend::FbCpp;

DatabaseBackend DatabaseFactory::getDefaultBackend()
{
    return defaultBackendM;
}

void DatabaseFactory::setDefaultBackend(DatabaseBackend backend)
{
    defaultBackendM = backend;
}

void DatabaseFactory::shutdown()
{
    FbCppDatabase::shutdownClients();
}

IDatabasePtr DatabaseFactory::createDatabase(DatabaseBackend backend)
{
    if (backend == DatabaseBackend::Default)
    {
        backend = defaultBackendM;
    }

    if (backend == DatabaseBackend::IBPP)
    {
        throw std::runtime_error("IBPP backend is no longer available");
    }
    else if (backend == DatabaseBackend::FbCpp)
    {
        return std::make_shared<FbCppDatabase>();
    }
    throw std::runtime_error("Unknown database backend");
}

IServicePtr DatabaseFactory::createService(DatabaseBackend backend)
{
    if (backend == DatabaseBackend::Default)
    {
        backend = defaultBackendM;
    }

    if (backend == DatabaseBackend::IBPP)
    {
        throw std::runtime_error("IBPP backend is no longer available");
    }
    else if (backend == DatabaseBackend::FbCpp)
    {
        return std::make_shared<FbCppService>();
    }
    throw std::runtime_error("Unknown service backend");
}

} // namespace fr
