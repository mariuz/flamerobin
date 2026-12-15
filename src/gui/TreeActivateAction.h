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

#ifndef FR_TREEACTIVATEACTION_H
#define FR_TREEACTIVATEACTION_H

#include "metadata/metadataitem.h"

// Values of the "OnTreeActivate" preference in conf-defs/fr_settings.confdef
enum TreeActivateSetting
{
    taShowProperties = 0,
    taShowColumnInfo = 1,
    taSelectFromOrExecute = 2,
    taSelectFromOrShowProperties = 3
};

constexpr int defaultTreeActivateSetting = taSelectFromOrShowProperties;

// Outcome of activating (double-clicking or pressing Enter on) a relation,
// procedure, or SQL function node in MainFrame::OnTreeItemActivate().
enum class TreeActivateOutcome
{
    FallbackToNodeType,
    LoadChildrenAndToggle,
    BrowseData,
    ExecuteProcedure,
    ExecuteFunction
};

inline TreeActivateOutcome resolveTreeActivateOutcome(NodeType nt, int setting)
{
    const bool isRelation = (nt == ntTable || nt == ntSysTable || nt == ntGTT
        || nt == ntView);
    if (setting == taShowColumnInfo
        && (isRelation || nt == ntProcedure || nt == ntFunctionSQL))
    {
        return TreeActivateOutcome::LoadChildrenAndToggle;
    }
    if (isRelation && (setting == taSelectFromOrExecute
        || setting == taSelectFromOrShowProperties))
    {
        return TreeActivateOutcome::BrowseData;
    }
    if (setting == taSelectFromOrExecute
        && (nt == ntProcedure || nt == ntFunctionSQL))
    {
        return (nt == ntProcedure)
            ? TreeActivateOutcome::ExecuteProcedure
            : TreeActivateOutcome::ExecuteFunction;
    }
    return TreeActivateOutcome::FallbackToNodeType;
}

#endif // FR_TREEACTIVATEACTION_H
