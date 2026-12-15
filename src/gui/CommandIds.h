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
#ifndef FR_COMMANDIDS_H
#define FR_COMMANDIDS_H

namespace Cmds
{
enum {
    // SQL View:
    View_Editor = 401,
    View_Statistics,
    View_Data,
    View_Profiler,
    View_SplitView,
    View_Wrap_long_lines,
    Find_Selected_Object,

    // SQL History
    History_Search,
    History_EnableLogging,

    // SQL Query
    Query_Execute,
    Query_Show_plan,
    Query_Explain,
    Query_Show_Statistics,
    Query_Show_Profiler,
    Query_Execute_selection,
    Query_Execute_from_cursor,
    Query_Execute_and_Fetch_All,
    Query_Commit,
    Query_Rollback,
    Query_Format,
    Query_BatchImport,
    // next 4: order is important, because EVT_MENU_RANGE is used
    Query_TransactionConcurrency,
    Query_TransactionReadDirty,
    Query_TransactionReadCommitted,
    Query_TransactionReadConsistency,
    Query_TransactionConsistency,
    Query_TransactionLockResolution,
    Query_TransactionReadOnly,

    // SQL Data grid
    DataGrid_Insert_row,
    DataGrid_Delete_row,
    DataGrid_SetFieldToNULL,
    DataGrid_FetchAll,
    DataGrid_CancelFetchAll,

    DataGrid_EditBlob,
    DataGrid_ExportBlob,
    DataGrid_ImportBlob,
    DataGrid_Copy_with_header,
    DataGrid_Copy_as_insert,
    DataGrid_Copy_as_inList,
    DataGrid_Copy_as_update,
    DataGrid_Copy_as_upins,
    DataGrid_Save_as_html,
    DataGrid_Save_as_csv,
    DataGrid_Save_as_tsv,
    DataGrid_Save_as_json,
    DataGrid_Save_as_xml,
    DataGrid_Save_as_excel,
    DataGrid_Save_as_markdown,
    DataGrid_Export_data,
    DataGrid_Log_changes,
    DataGrid_AutofitColumns,
    DataGrid_AutofitRows,
    Query_Cancel,
    // an SQL editor between a tab of the main window and its own window
    View_MoveToWindow,
    // Keep new IDs at the end of this range so saved shortcut IDs don't shift
    DataGrid_EditJson,

    Menu_RegisterServer = 600,
    Menu_Manual,
    Menu_RelNotes,
    Menu_License,
    Menu_URLHomePage,
    Menu_URLProjectPage,
    Menu_URLFeatureRequest,
    Menu_URLBugReport,
    Menu_URLMcpGuide,
    Menu_CheckForUpdates,
    Menu_NewObject,
    Menu_DatabaseRegistrationInfo,
    Menu_RegisterDatabase,
    Menu_CreateDatabase,
    Menu_ManageUsers,
    Menu_UnRegisterServer,
    Menu_ServerProperties,
    Menu_Reconnect,
    Menu_ConnectAs,
    Menu_ExecuteProcedure,
    Menu_UnRegisterDatabase,
    Menu_Backup,
    Menu_Restore,
    Menu_Connect,
    Menu_Disconnect,
    Menu_ExecuteStatements,
    Menu_CompareSchemas,
    Menu_SessionMonitor,
    Menu_DatabaseMaintenanceDashboard,
    Menu_CopyCallSignature,
    Menu_GenerateExecuteTemplate,
    Menu_InteractiveExecuteRoutine,
    Menu_IsqlTerminal,
    Menu_CreateObject,
    Menu_CreateCSVExternalTable,
    Menu_DatabasePreferences,
    Menu_ShowAllGeneratorValues,
    Menu_BrowseData,
    Menu_ExportData,
    Menu_ImportData,
    Menu_ObjectProperties,
    Menu_ObjectRefresh,
    Menu_DropObject,
    Menu_ShowGeneratorValue,
    Menu_SetGeneratorValue,
    Menu_AddColumn,
    Menu_RestoreIntoNew,
    Menu_MonitorEvents,
    Menu_MonitorTransactions,
    Menu_GetServerVersion,
    Menu_AlterObject,
    Menu_DropDatabase,
    Menu_RecreateDatabase,
    Menu_DatabaseProperties,
    Menu_GenerateData,
    Menu_CloneDatabase,
    Menu_MoveDatabaseToServer,
    Menu_ExecuteFunction,
    Menu_ShowStatisticsValue,
    Menu_SetStatisticsValue,
    Menu_ShowAllStatisticsValue,
    Menu_RebuildObject,
    Menu_ActiveObject,
    Menu_InactiveObject,
    Menu_SetSqlSecurity,
    Menu_ShutdownDatabase,
    Menu_StartupDatabase,
    Menu_Maintenance,
    Menu_SetReplicaMode,
    Menu_ReplicationStatus,
    Menu_VisualizeSchema,
    Menu_CreateDockerFirebird,
    Menu_VectorInstallerWizard,
    Menu_SystemPrivilegeMatrix,
    Menu_BackupScheduler,
    Menu_BenchmarkTest,
    Menu_ClearMasterPassword,

        // view menu
        Menu_ToggleStatusBar,
        Menu_ToggleSearchBar,
        Menu_ToggleHideServers,
        Menu_ToggleHideDatabases,

        // create new ... (stuff)
        Menu_CreateCollation,
        Menu_CreateDBTrigger,
        Menu_CreateDDLTrigger,
        Menu_CreateDMLTrigger,
        Menu_CreateDomain,
        Menu_CreateException, 
        Menu_CreateFunction,
        Menu_CreateGTTTable,
        Menu_CreateGenerator, 
        Menu_CreateIndex,
        Menu_CreatePackage,
        Menu_CreateProcedure,
        Menu_CreateRole,
        Menu_CreateTable,         
        Menu_CreateUDF,
        Menu_CreateUser,
        Menu_CreateView,

        // blob editor
        BlobEditor_ChangeLineBreak,
        BlobEditor_Menu_BLOB,
        BlobEditor_Menu_BLOBSaveToFile,
        BlobEditor_Menu_BLOBLoadFromFile,
        BlobEditor_ProgressCancel,

        // Script As menu actions
        Menu_ScriptAsMenu,
        Menu_ScriptAsSelect,
        Menu_ScriptAsInsert,
        Menu_ScriptAsUpdate,
        Menu_ScriptAsDelete,
        Menu_ScriptAsMerge,
        Menu_ScriptAsCreate,
        Menu_ScriptAsAlter,
        Menu_ScriptAsDrop,
        Menu_ScriptAsExecute,

        // dockable panes of the main window (#841)
        Menu_ResetWindowLayout,

        // 100 templates
        Menu_TemplateFirst = 800, 
        Menu_TemplateLast = 899,
        Menu_TemplateMenu,

        // for easier copy/paste of above items (no need to mess with comma)
        Last_menu
    };
};

#endif
