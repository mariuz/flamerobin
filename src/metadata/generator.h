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

#ifndef FR_GENERATOR_H
#define FR_GENERATOR_H

#include <optional>

#include "metadata/collection.h"
#include "metadata/database.h"
#include "metadata/privilege.h"

class ProgressIndicator;

class Generator : public MetadataItem
{
    friend class Generators;

    static std::string getLoadStatement();
private:
    std::optional<int64_t> valueM;
    std::optional<int64_t> initialValueM;
    std::optional<int64_t> incrementalValueM;
    bool generatorMetadataLoadedM = false;
    std::vector<Privilege> privilegesM;
    bool hasValue() const { return valueM.has_value(); }
    bool loadProperties(fr::IStatementPtr& statement);
    bool loadValue(MetadataLoader* loader, const std::string& name);
protected:
    virtual void loadProperties();
public:
    Generator(DatabasePtr database, const wxString& name);

    virtual void invalidate();
    void loadValue();
    int64_t getValue();

    virtual const wxString getTypeName() const;
    virtual void acceptVisitor(MetadataItemVisitor* visitor);
    wxString getSource();
    std::vector<Privilege>* getPrivileges(bool splitPerGrantor = true);
};

class Generators : public MetadataCollection<Generator>
{
    static std::string getLoadStatement(bool isFB30OrHigher);
protected:
    virtual void loadChildren();
public:
    Generators(DatabasePtr database);

    virtual void acceptVisitor(MetadataItemVisitor* visitor);
    void load(ProgressIndicator* progressIndicator);
    virtual const wxString getTypeName() const;
};

#endif
