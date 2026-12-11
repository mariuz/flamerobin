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
#include "config/Config.h"
#include "metadata/ODSVersion.h"
#include "firebird_ods.h"
#include "sql/firebird_keyword_sets.hpp"
#include "sql/SqlTokenizer.h"

// SqlTokenizerConfigCache: class to cache user preference for keyword case
class SqlTokenizerConfigCache : public ConfigCache
{
private:
    bool sqlKeywordsUpperCaseM;
protected:
    virtual void loadFromConfig()
    {
        sqlKeywordsUpperCaseM = config().get("SQLKeywordsUpperCase",
            true);
    }
public:
    SqlTokenizerConfigCache() : ConfigCache(config()) {}

    static SqlTokenizerConfigCache& get()
    {
        static SqlTokenizerConfigCache stcc;
        return stcc;
    }

    bool getSqlKeywordsUpperCase()
    {
        ensureCacheValid();
        return sqlKeywordsUpperCaseM;
    }
};

SqlTokenizer::SqlTokenizer()
    : termM(";")
{
    init();
}

SqlTokenizer::SqlTokenizer(const wxString& statement)
    : sqlM(statement), termM(";")
{
    init();
}

namespace
{
const FirebirdKeywordSetData& getKeywordSetForVersion(int major)
{
    if (major <= 2)
        return fbKeywordSet25;
    if (major == 3)
        return fbKeywordSet30;
    if (major == 4)
        return fbKeywordSet40;
    if (major == 5)
        return fbKeywordSet50;
    return fbKeywordSet60;
}

void appendCaseKeyword(wxArrayString& keywords, const char* keyword,
    bool upperCase)
{
    wxString word(wxString::FromUTF8(keyword));
    keywords.Add(upperCase ? word.Upper() : word.Lower());
}
}

/*static*/
wxString SqlTokenizer::getKeyword(SqlTokenType token)
{
    return getKeyword(token,
        SqlTokenizerConfigCache::get().getSqlKeywordsUpperCase());
}

/*static*/
wxString SqlTokenizer::getKeyword(SqlTokenType token, bool upperCase)
{
    if (upperCase)
    {
        static TokenToKeywordMap keywordsUpperCase;
        if (keywordsUpperCase.empty())
        {
            const KeywordToTokenMap& keywordsMap = getKeywordToTokenMap();
            for (KeywordToTokenMap::const_iterator it = keywordsMap.begin();
                it != keywordsMap.end(); ++it)
            {
                keywordsUpperCase.insert(TokenToKeywordEntry((*it).second,
                    (*it).first.Upper()));
            }
        }
        TokenToKeywordMap::const_iterator pos = keywordsUpperCase.find(token);
        if (pos != keywordsUpperCase.end())
            return (*pos).second;
    }
    else
    {
        static TokenToKeywordMap keywordsLowerCase;
        if (keywordsLowerCase.empty())
        {
            const KeywordToTokenMap& keywordsMap = getKeywordToTokenMap();
            for (KeywordToTokenMap::const_iterator it = keywordsMap.begin();
                it != keywordsMap.end(); ++it)
            {
                keywordsLowerCase.insert(TokenToKeywordEntry((*it).second,
                    (*it).first.Lower()));
            }
        }
        TokenToKeywordMap::const_iterator pos = keywordsLowerCase.find(token);
        if (pos != keywordsLowerCase.end())
            return (*pos).second;
    }
    return wxEmptyString;
}

/*static*/
const SqlTokenizer::KeywordToTokenMap& SqlTokenizer::getKeywordToTokenMap()
{
    static KeywordToTokenMap keywords;
    if (keywords.empty())
    {
        static const struct {wxString name; SqlTokenType type; } entries[] =
        {
            #include "keywordtokens.hpp"
            // this element makes for simpler code: all lines in the file can
            // end with a comma, and it is used as the stop marker
            { "", tkUNKNOWN }
        };
        for (int i = 0; entries[i].type != tkUNKNOWN; i++)
        {
            keywords.insert(KeywordToTokenEntry(
                wxString(entries[i].name).Upper(), entries[i].type));
        }
    }
    return keywords;
}

/*static*/
wxArrayString SqlTokenizer::getKeywords(KeywordCase kwc)
{
    return getKeywords(kwc, -1, -1);
}

/*static*/
wxArrayString SqlTokenizer::getKeywords(KeywordCase kwc, int odsMajor,
    int odsMinor)
{
    wxArrayString keywords;
    const FirebirdKeywordVersion version(
        normalizeKeywordVersion(odsMajor, odsMinor));
    const FirebirdKeywordSetData& keywordSet(
        getKeywordSetForVersion(version.major));
    keywords.Alloc(keywordSet.keywordsCount + 2);

    // Use the cached config value so we do not hit the config map on
    // every getKeywords call. The cache invalidates itself when the
    // user changes the setting in Preferences.
    bool upperCase = (kwc == kwUpperCase) || (kwc == kwDefaultCase
        && SqlTokenizerConfigCache::get().getSqlKeywordsUpperCase());
    for (size_t i = 0; i < keywordSet.keywordsCount; ++i)
    {
        appendCaseKeyword(keywords, keywordSet.keywords[i], upperCase);
    }
    appendCaseKeyword(keywords, "TERM", upperCase);
    appendCaseKeyword(keywords, "TERMINATOR", upperCase);
    keywords.Sort();
    return keywords;
}

/*static*/
wxString SqlTokenizer::getKeywordsString(KeywordCase kwc)
{
    return getKeywordsString(kwc, -1, -1);
}

/*static*/
wxString SqlTokenizer::getKeywordsString(KeywordCase kwc, int odsMajor,
    int odsMinor)
{
    wxArrayString keywordsArray(getKeywords(kwc, odsMajor, odsMinor));
    wxString keywords;
    for (size_t i = 0; i < keywordsArray.size(); ++i)
    {
        if (i)
            keywords += " ";
        keywords += keywordsArray[i];
    }
    return keywords;
}

/*static*/
SqlTokenType SqlTokenizer::getKeywordTokenType(const wxString& word)
{
    if (word.IsEmpty())
        return tkIDENTIFIER;

    const KeywordToTokenMap& keywords = getKeywordToTokenMap();
    KeywordToTokenMap::const_iterator pos = keywords.find(word.Upper());
    if (pos != keywords.end())
        return (*pos).second;
    return tkIDENTIFIER;
}

namespace
{
// Compares word case-insensitively with an upper-case ASCII keyword,
// without creating any temporary strings.
bool equalsKeywordNoCase(const wxString& word, const char* keyword)
{
    const char* k = keyword;
    for (wxString::const_iterator it = word.begin(); it != word.end();
        ++it, ++k)
    {
        if (*k == '\0')
            return false;
        const wxUniChar c = *it;
        if (!c.IsAscii())
            return false;
        char ch = static_cast<char>(c.GetValue());
        if (ch >= 'a' && ch <= 'z')
            ch = static_cast<char>(ch - 'a' + 'A');
        if (ch != *k)
            return false;
    }
    return *k == '\0';
}
} // namespace

/*static*/
bool SqlTokenizer::isReservedWord(const wxString& word)
{
    return isReservedWord(word, -1, -1);
}

/*static*/
bool SqlTokenizer::isReservedWord(const wxString& word, int odsMajor,
    int odsMinor)
{
    if (word.IsEmpty())
        return false;

    // case-insensitive comparison without temporary upper-cased strings
    if (equalsKeywordNoCase(word, "TERM")
        || equalsKeywordNoCase(word, "TERMINATOR"))
    {
        return true;
    }

    const FirebirdKeywordVersion version(
        normalizeKeywordVersion(odsMajor, odsMinor));
    const FirebirdKeywordSetData& keywordSet(
        getKeywordSetForVersion(version.major));
    for (size_t i = 0; i < keywordSet.reservedCount; ++i)
    {
        if (equalsKeywordNoCase(word, keywordSet.reserved[i]))
            return true;
    }
    return false;
}

/*static*/
bool SqlTokenizer::isKeyword(const wxString& word, int odsMajor, int odsMinor)
{
    if (word.IsEmpty())
        return false;

    // case-insensitive comparison without temporary upper-cased strings
    if (equalsKeywordNoCase(word, "TERM")
        || equalsKeywordNoCase(word, "TERMINATOR"))
    {
        return true;
    }

    const FirebirdKeywordVersion version(
        normalizeKeywordVersion(odsMajor, odsMinor));
    const FirebirdKeywordSetData& keywordSet(
        getKeywordSetForVersion(version.major));
    for (size_t i = 0; i < keywordSet.keywordsCount; ++i)
    {
        if (equalsKeywordNoCase(word, keywordSet.keywords[i]))
            return true;
    }
    return false;
}


/*static*/
SqlTokenizer::FirebirdKeywordVersion SqlTokenizer::normalizeKeywordVersion(
    int odsMajor, int odsMinor)
{
    if (odsMajor <= 0)
        return FirebirdKeywordVersion{5, 0};

    if (odsMajor <= fr::ODSVersion::ODS_FB25_MAJOR)
        return FirebirdKeywordVersion{2, 5};
    if (odsMajor == fr::ODSVersion::ODS_FB30_MAJOR)
        return FirebirdKeywordVersion{3, 0};
    if (odsMajor == fr::ODSVersion::ODS_FB40_MAJOR) // ODS 13 (FB4 / FB5)
    {
        if (odsMinor <= fr::ODSVersion::ODS_FB40_MINOR)
            return FirebirdKeywordVersion{4, 0};
        return FirebirdKeywordVersion{5, 0};
    }

    if (odsMajor >= fr::ODSVersion::ODS_FB60_MAJOR)
        return FirebirdKeywordVersion{6, 0};

    return FirebirdKeywordVersion{5, 0};
}

SqlTokenType SqlTokenizer::getCurrentToken()
{
    return sqlTokenTypeM;
}

wxString SqlTokenizer::getCurrentTokenString()
{
    if (sqlTokenStartM && sqlTokenEndM && sqlTokenEndM > sqlTokenStartM)
        return wxString(sqlTokenStartM, sqlTokenEndM);
    return wxEmptyString;
}

bool SqlTokenizer::isKeywordToken()
{
    return sqlTokenTypeM > tk_KEYWORDS_START_HERE;
}

void SqlTokenizer::init()
{
    sqlTokenEndM = sqlTokenStartM = sqlM.c_str();
    nextToken();
}

int SqlTokenizer::getCurrentTokenPosition()
{
    return (sqlTokenStartM - sqlM.c_str());
}

// same as nextToken, but skips whitespace, comments and optionally parenthesis
bool SqlTokenizer::jumpToken(bool skipParenthesis)
{
    int parencount = 0;
    while (true)
    {
        if (!nextToken())
            return false;
        SqlTokenType stt = getCurrentToken();
        if (stt == tkPARENOPEN && skipParenthesis)
            parencount++;
        if (stt != tkWHITESPACE && stt != tkCOMMENT && parencount == 0)
            break;
        if (stt == tkPARENCLOSE && skipParenthesis)
            parencount--;
        if (parencount < 0)
            parencount = 0;
    }
    return true;
}

bool SqlTokenizer::nextToken()
{
    sqlTokenStartM = sqlTokenEndM;
    if (sqlTokenEndM == 0 || *sqlTokenEndM == 0)
    {
        sqlTokenTypeM = tkEOF;
        return false;
    }
    // use wxChar* member to scan
    wxChar c = *sqlTokenEndM;
    if ((c == 'x' || c == 'X') && *(sqlTokenEndM + 1) == '\'')
        hexStringToken();
    else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))
        keywordIdentifierToken();
    else if (c >= '0' && c <= '9')
        numberToken();
    else if (c == '"')
        quotedIdentifierToken();
    else if (c == '\'')
        stringToken();
    else if (c == '(')
        symbolToken(tkPARENOPEN);
    else if (c == ')')
        symbolToken(tkPARENCLOSE);
    else if (c == '=')
    {
        if (*(sqlTokenEndM + 1) == '>')
        {
            sqlTokenTypeM = kwNAMED_ARG_ASSIGN;
            sqlTokenEndM += 2;
        }
        else
            symbolToken(tkEQUALS);
    }
    else if (c == ',')
        symbolToken(tkCOMMA);
    else if (c == '/' && *(sqlTokenEndM + 1) == '*')
        multilineCommentToken();
    else if (c == '-' && *(sqlTokenEndM + 1) == '-')
        singleLineCommentToken();
    else if (wxIsspace(c))
        whitespaceToken();
    else if (c == ':')
    {
        if (*(sqlTokenEndM + 1) == '=')
        {
            sqlTokenTypeM = kwBIND_PARAM;
            sqlTokenEndM += 2;
        }
        else
            defaultToken();
    }
    else if (c == '|')
    {
        if (*(sqlTokenEndM + 1) == '|')
        {
            sqlTokenTypeM = kwCONCATENATE;
            sqlTokenEndM += 2;
        }
        else
            defaultToken();
    }
    else
        defaultToken();
    return true;
}

void SqlTokenizer::setStatement(const wxString& statement)
{
    sqlM = statement;
    init();
}

void SqlTokenizer::defaultToken()
{
    if (wxStricmp(sqlTokenStartM, termM.c_str()) == 0)
    {
        sqlTokenTypeM = tkTERM;
        sqlTokenEndM = sqlTokenStartM + termM.Length();
        return;
    }

    // this is needed for new terminator string
    while (true)
    {
        // increase the size until we hit either whitespace, terminator, EOF
        // or some of significant characters
        sqlTokenEndM++;
        if (*sqlTokenEndM == 0
            || *sqlTokenEndM == ','
            || *sqlTokenEndM == '(' || *sqlTokenEndM == ')'
            || *sqlTokenEndM == '+' || *sqlTokenEndM == '-'
            || *sqlTokenEndM == '/' || *sqlTokenEndM == '*'
            || wxIsspace(*sqlTokenEndM)
            || wxStricmp(sqlTokenEndM, termM.c_str()) == 0  )
        {
            break;
        }
    }
    // check whether it's a keyword (for operators like ||, !=, etc.)
    wxString checkKW(sqlTokenStartM, sqlTokenEndM);
    SqlTokenType keywordType = getKeywordTokenType(checkKW);
    if (keywordType != tkIDENTIFIER)
        sqlTokenTypeM = keywordType;
    else
        sqlTokenTypeM = tkUNKNOWN;
}

void SqlTokenizer::keywordIdentifierToken()
{
    sqlTokenTypeM = tkIDENTIFIER;
    // identifier must start with letter 'a'..'z', and may continue with
    // those same letters, numbers and the characters '_' and '$'
    wxChar c = *sqlTokenEndM;
    wxASSERT((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'));
    do
    {
        sqlTokenEndM++;
        c = *sqlTokenEndM;
    }
    while (c != 0 && ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
        || (c >= '0' && c <= '9') || c == '_' || c == '$'));

    // check whether it's a keyword, and not an identifier
    wxString checkKW(sqlTokenStartM, sqlTokenEndM);
    SqlTokenType keywordType = getKeywordTokenType(checkKW);
    if (keywordType != tkIDENTIFIER)
        sqlTokenTypeM = keywordType;
}

void SqlTokenizer::multilineCommentToken()
{
    sqlTokenTypeM = tkCOMMENT;
    wxASSERT(*sqlTokenEndM == '/' && *(sqlTokenEndM + 1) == '*');
    sqlTokenEndM += 2;
    // scan until end of comment, or until "\0" found
    while (*sqlTokenEndM != 0)
    {
        if (*sqlTokenEndM == '*' && *(sqlTokenEndM + 1) == '/')
        {
            sqlTokenEndM += 2;
            break;
        }
        sqlTokenEndM++;
    }
}

void SqlTokenizer::quotedIdentifierToken()
{
    sqlTokenTypeM = tkIDENTIFIER;
    wxASSERT(*sqlTokenEndM == '"');
    sqlTokenEndM++;
    // scan until after next double quote char, or until "\0" found
    while (*sqlTokenEndM != 0)
    {
        if (*sqlTokenEndM == '"')
        {
            sqlTokenEndM++;
            // scan over escaped quotes
            if (*sqlTokenEndM != '"')
                break;
        }
        sqlTokenEndM++;
    }
}

void SqlTokenizer::singleLineCommentToken()
{
    sqlTokenTypeM = tkCOMMENT;
    wxASSERT(*sqlTokenEndM == '-' && *(sqlTokenEndM + 1) == '-');
    sqlTokenEndM += 2;
    // scan until end of line, or until "\0" found
    while (*sqlTokenEndM != 0)
    {
        if (*sqlTokenEndM == '\n')
        {
            sqlTokenEndM++;
            if (*sqlTokenEndM == '\r')
                sqlTokenEndM++;
            break;
        }
        sqlTokenEndM++;
    }
}

void SqlTokenizer::stringToken()
{
    sqlTokenTypeM = tkSTRING;
    wxASSERT(*sqlTokenEndM == '\'');
    sqlTokenEndM++;
    // scan until after next quote char, or until "\0" found
    while (*sqlTokenEndM != 0)
    {
        if (*sqlTokenEndM == '\'')
        {
            sqlTokenEndM++;
            // scan over escaped quotes
            if (*sqlTokenEndM != '\'')
                break;
        }
        sqlTokenEndM++;
    }
}

inline void SqlTokenizer::symbolToken(SqlTokenType type)
{
    sqlTokenTypeM = type;
    sqlTokenEndM++;
}

void SqlTokenizer::whitespaceToken()
{
    sqlTokenTypeM = tkWHITESPACE;
    wxASSERT(wxIsspace(*sqlTokenEndM));
    sqlTokenEndM++;
    // scan until non-whitespace, or until "\0" found
    while (*sqlTokenEndM != 0 && wxIsspace(*sqlTokenEndM))
        sqlTokenEndM++;
}

void SqlTokenizer::hexStringToken()
{
    sqlTokenTypeM = tkNUMBER;
    // scan x'...' or X'...'
    sqlTokenEndM += 2;
    while (*sqlTokenEndM != 0)
    {
        if (*sqlTokenEndM == '\'')
        {
            sqlTokenEndM++;
            break;
        }
        sqlTokenEndM++;
    }
}

void SqlTokenizer::numberToken()
{
    sqlTokenTypeM = tkNUMBER;
    wxChar c = *sqlTokenEndM;
    wxChar next = *(sqlTokenEndM + 1);

    // Check for 0x (hex), 0b (binary), 0o (octal) prefixes
    if (c == '0' && (next == 'x' || next == 'X'))
    {
        sqlTokenEndM += 2;
        while (*sqlTokenEndM != 0)
        {
            wxChar ch = *sqlTokenEndM;
            if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F') || ch == '_')
                sqlTokenEndM++;
            else
                break;
        }
        return;
    }
    if (c == '0' && (next == 'b' || next == 'B'))
    {
        sqlTokenEndM += 2;
        while (*sqlTokenEndM != 0)
        {
            wxChar ch = *sqlTokenEndM;
            if (ch == '0' || ch == '1' || ch == '_')
                sqlTokenEndM++;
            else
                break;
        }
        return;
    }
    if (c == '0' && (next == 'o' || next == 'O'))
    {
        sqlTokenEndM += 2;
        while (*sqlTokenEndM != 0)
        {
            wxChar ch = *sqlTokenEndM;
            if ((ch >= '0' && ch <= '7') || ch == '_')
                sqlTokenEndM++;
            else
                break;
        }
        return;
    }

    // Standard decimal / floating point with underscores
    bool hasDot = false;
    bool hasExp = false;
    while (*sqlTokenEndM != 0)
    {
        wxChar ch = *sqlTokenEndM;
        if ((ch >= '0' && ch <= '9') || ch == '_')
        {
            sqlTokenEndM++;
        }
        else if (ch == '.' && !hasDot && !hasExp)
        {
            wxChar nextCh = *(sqlTokenEndM + 1);
            if (nextCh >= '0' && nextCh <= '9')
            {
                hasDot = true;
                sqlTokenEndM++;
            }
            else
            {
                break;
            }
        }
        else if ((ch == 'e' || ch == 'E') && !hasExp)
        {
            hasExp = true;
            sqlTokenEndM++;
            wxChar nextCh = *sqlTokenEndM;
            if (nextCh == '+' || nextCh == '-')
                sqlTokenEndM++;
        }
        else
        {
            break;
        }
    }
}

/*static*/
bool SqlTokenizer::isSystemTableSelect(const wxString& statement)
{
    SqlTokenizer tokenizer(statement);
    SqlTokenType token = tokenizer.getCurrentToken();
    if (token == tkWHITESPACE || token == tkCOMMENT)
    {
        if (!tokenizer.jumpToken(false))
            return false;
        token = tokenizer.getCurrentToken();
    }
    if (token != kwSELECT && token != kwWITH)
        return false;

    bool afterFromOrJoin = false;
    while (tokenizer.jumpToken(false))
    {
        token = tokenizer.getCurrentToken();
        if (afterFromOrJoin && token != tkPARENOPEN)
        {
            wxString name(tokenizer.getCurrentTokenString().Upper());
            if (name.StartsWith("\""))
                name = name.Mid(1);
            if (name.StartsWith("RDB$") || name.StartsWith("MON$")
                || name.StartsWith("SEC$"))
            {
                return true;
            }
        }
        afterFromOrJoin = (token == kwFROM || token == kwJOIN);
    }
    return false;
}
