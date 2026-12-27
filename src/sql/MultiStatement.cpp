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

#include "sql/MultiStatement.h"
#include "sql/SqlTokenizer.h"

SingleStatement::SingleStatement()
    : typeM(stInvalid)
{
}

SingleStatement::SingleStatement(const wxString& sql)
    : sqlM(sql), typeM(stOther)
{
    SqlTokenizer tk(sql);
    // set stt1 and stt2 to first and second relevant token
    SqlTokenType stt1 = tk.getCurrentToken();
    while (stt1 == tkCOMMENT || stt1 == tkWHITESPACE)
    {
        tk.nextToken();
        stt1 = tk.getCurrentToken();
    }
    tk.jumpToken(false);
    SqlTokenType stt2 = tk.getCurrentToken();

    // make sure that only exact forms of the statements are recognized
    // pass everything else to the engine, to allow for stuff like
    // "ROLLBACK WORK TO SAVEPOINT SP23"
    // and to catch missing terminators (which would silently swallow the
    // next statement, see SF.net tracker #3375476)
    switch (stt1)
    {
        case kwCOMMIT:
            // allow for "COMMIT" or "COMMIT WORK" only
            if (stt2 == kwWORK)
            {
                tk.jumpToken(false);
                stt2 = tk.getCurrentToken();
            }
            if (stt2 == tkEOF)
                typeM = stCommit;
            break;

        case kwROLLBACK:
            // allow for "ROLLBACK" or "ROLLBACK WORK" only
            if (stt2 == kwWORK)
            {
                tk.jumpToken(false);
                stt2 = tk.getCurrentToken();
            }
            if (stt2 == tkEOF)
                typeM = stRollback;
            break;

        case kwSET:
            // allow for "SET TERM", "SET AUTO" or "SET AUTODDL" only
            // with an (optional) parameter that the calling code can access
            if (stt2 == kwTERMINATOR || stt2 == kwAUTO || stt2 == kwAUTODDL)
            {
                tk.jumpToken(false);
                thirdStringM = tk.getCurrentTokenString();
                tk.jumpToken(false);
                if (tk.getCurrentToken() == tkEOF)
                {
                    if (stt2 == kwTERMINATOR)
                        typeM = stSetTerm;
                    else
                        typeM = stSetAutoDDL;
                }
            }
            break;

        case tkEOF:
            typeM = stEmpty;
            break;

        default:
            break;
    }
}

bool SingleStatement::isCommitStatement() const
{
    return typeM == stCommit;
}

bool SingleStatement::isEmptyStatement() const
{
    return typeM == stEmpty;
}

bool SingleStatement::isRollbackStatement() const
{
    return typeM == stRollback;
}

bool SingleStatement::isSetTermStatement(wxString& newTerm) const
{
    if (typeM != stSetTerm)
        return false;

    newTerm = thirdStringM;
    return true;
}

bool SingleStatement::isSetAutoDDLStatement(wxString& newSetting) const
{
    if (typeM != stSetAutoDDL)
        return false;

    newSetting = thirdStringM;
    return true;
}

bool SingleStatement::isValid() const
{
    return typeM != stInvalid;
}

wxString SingleStatement::getSql() const
{
    return sqlM;
}

//! MultiStatement class
MultiStatement::MultiStatement(const wxString& sql, const wxString& terminator)
    : oldOffsetM(0), searchOffsetM(0), lastOffsetM(0),
      atEndM(false), sqlM(sql), terminatorM(terminator)
{
    oldPosM = searchPosM = lastPosM = sqlM.begin();
}

SingleStatement MultiStatement::getNextStatement()
{
    if (atEndM)    // end marked in previous iteration
        return SingleStatement();

    wxString interesting("'/-");
    if (!terminatorM.empty())
        interesting += *terminatorM.begin();
    wxString::const_iterator searchEnd = sqlM.end();

    auto advanceSearchTo = [&](wxString::const_iterator nextPos)
    {
        searchOffsetM += static_cast<int>(nextPos - searchPosM);
        searchPosM = nextPos;
    };

    oldPosM = searchPosM;
    oldOffsetM = searchOffsetM;
    while (true)
    {
        lastPosM = searchEnd;
        wxString::const_iterator p = std::find_first_of(searchPosM, searchEnd,
            interesting.begin(), interesting.end());
        if (p == searchEnd)
        {
            lastOffsetM = searchOffsetM
                + static_cast<int>(searchEnd - searchPosM);
            atEndM = true;
        }
        else
        {
            // scan over embedded quotes
            if (*p == '\'')
            {
                wxString::const_iterator next = std::find(p + 1, searchEnd, '\'');
                if (next != searchEnd)
                {
                    ++next;
                    advanceSearchTo(next);
                    continue;
                }
                advanceSearchTo(searchEnd);
                lastOffsetM = searchOffsetM;
            }
            // scan over single-line comment
            else if (*p == '-' && p + 1 != searchEnd && *(p + 1) == '-')
            {
                wxString::const_iterator next = std::find(p + 2, searchEnd, '\n');
                if (next != searchEnd)
                {
                    ++next;
                    advanceSearchTo(next);
                    continue;
                }
                advanceSearchTo(searchEnd);
                lastOffsetM = searchOffsetM;
            }
            // scan over multi-line comment
            else if (*p == '/' && p + 1 != searchEnd && *(p + 1) == '*')
            {
                wxString commentEnd("*/");
                wxString::const_iterator next = std::search(p + 2, searchEnd,
                    commentEnd.begin(), commentEnd.end());
                if (next != searchEnd)
                {
                    next += commentEnd.size();
                    advanceSearchTo(next);
                    continue;
                }
                advanceSearchTo(searchEnd);
                lastOffsetM = searchOffsetM;
            }
            // ignore partial matches with terminator
            else
            {
                wxString::const_iterator p1 = terminatorM.begin();
                wxString::const_iterator p2 = p;
                while (p1 != terminatorM.end() && p2 != sqlM.end()) //Was this the original idea? at least no more errors while debugging ;)
                {
                    if (*p1 != *p2)
                        break;
                    p1++;
                    p2++;
                }
                if (p1 != terminatorM.end())
                {
                    advanceSearchTo(p + 1);
                    continue;
                }
                lastPosM = p;
                lastOffsetM = searchOffsetM + static_cast<int>(p - searchPosM);
                advanceSearchTo(p2);
            }
            if (searchPosM == searchEnd)
                atEndM = true;
        }

        wxString sql(oldPosM, lastPosM);
        SingleStatement ss(sql);

        wxString newTerm;                   // change terminator
        if (ss.isSetTermStatement(newTerm))
        {
            terminatorM = newTerm;
            if (newTerm.empty())    // the caller should decide what to do as
                return ss;          // we don't want to popup msgbox from here
            if (atEndM)             // terminator is the last statement
                return SingleStatement();

            interesting = "'/-";
            interesting += *terminatorM.begin();
            oldPosM = searchPosM;
            oldOffsetM = searchOffsetM;
            continue;
        }
        return ss;
    }
}

SingleStatement MultiStatement::getStatementAt(int position, int& offset)
{
    oldPosM = searchPosM = lastPosM = sqlM.begin();
    oldOffsetM = searchOffsetM = lastOffsetM = 0;
    atEndM = false;
    while (true)
    {
        SingleStatement s = getNextStatement();
        if (!s.isValid() || lastOffsetM >= position)
        {
            offset = oldOffsetM;
            return s;
        }
    }
}

void MultiStatement::setTerminator(const wxString& newTerm)
{
    terminatorM = newTerm;
}

wxString MultiStatement::getTerminator() const
{
    return terminatorM;
}

int MultiStatement::getStart() const
{
    return oldOffsetM;
}

int MultiStatement::getEnd() const
{
    return lastOffsetM;
}

