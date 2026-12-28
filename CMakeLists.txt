cmake_minimum_required(VERSION 3.18)

option(ENABLE_VCPKG "Enable vcpkg for dependency management" ON)
option(ENABLE_ASAN "Enable AddressSanitizer (ASan) for memory error detection" OFF)
option(ENABLE_CRT_LEAK_CHECK "Enable CRT Debug Heap leak reporting on exit (MSVC Debug builds only)" OFF)
set(VCPKG_ROOT "${CMAKE_SOURCE_DIR}/vcpkg")
if(ENABLE_VCPKG AND EXISTS "${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
    set(CMAKE_TOOLCHAIN_FILE "${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
elseif(NOT ENABLE_VCPKG)
    # If VCPKG is disabled, ensure toolchain file is not set to a relative path from presets
    if(CMAKE_TOOLCHAIN_FILE MATCHES "vcpkg.cmake$")
        unset(CMAKE_TOOLCHAIN_FILE CACHE)
        unset(CMAKE_TOOLCHAIN_FILE)
    endif()
endif()

project(flamerobin)

message(STATUS "DEBUG: CMAKE_GENERATOR=${CMAKE_GENERATOR}")
message(STATUS "DEBUG: CMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}")
message(STATUS "DEBUG: VCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}")
message(STATUS "DEBUG: VCPKG_INSTALLED_DIR=${VCPKG_INSTALLED_DIR}")

# Set a default build type if none was specified
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  message(STATUS "Setting build type to 'Debug' as none was specified.")
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Choose the type of build, options are: None Debug Release RelWithDebInfo MinSizeRel." FORCE)
endif()

# Add maximum debug information to Debug builds for better debugging.
if(NOT MSVC)
  set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -g3")
endif()

if(MSVC)
  if(VCPKG_TARGET_TRIPLET MATCHES "-static$" OR VCPKG_CRT_LINKAGE STREQUAL "static")
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  else()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  endif()
endif()

#--------------------------------------
# AddressSanitizer (ASan) support
# Enable with: cmake -DENABLE_ASAN=ON ..
# Microsoft docs: https://learn.microsoft.com/cpp/sanitizers/asan
if(ENABLE_ASAN)
    message(STATUS "AddressSanitizer (ASan) ENABLED")
    if(MSVC)
        # MSVC: /fsanitize=address requires Debug or RelWithDebInfo builds.
        # Note: incompatible with /RTC1 – CMake's Debug flags include /RTC1 by default;
        # we strip it here to avoid the cl.exe D9025 override warning.
        string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
        string(REPLACE "/RTC1" "" CMAKE_C_FLAGS_DEBUG   "${CMAKE_C_FLAGS_DEBUG}")
        add_compile_options(/fsanitize=address)
        # Disable incremental linking – required by ASan on MSVC
        add_link_options(/INCREMENTAL:NO)
    else()
        # GCC / Clang: enable ASan + LeakSanitizer together
        add_compile_options(-fsanitize=address,leak -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address,leak)
    endif()
endif()

#--------------------------------------
# CRT Debug Heap leak reporting (MSVC Debug builds)
# Enable with: cmake -DENABLE_CRT_LEAK_CHECK=ON ..
# Microsoft docs: https://learn.microsoft.com/cpp/c-runtime-library/reference/crtsetdbgflag
if(ENABLE_CRT_LEAK_CHECK AND MSVC)
    message(STATUS "CRT Debug Heap leak check ENABLED")
    add_compile_definitions($<$<CONFIG:Debug>:FR_CRT_LEAK_CHECK>)
endif()

# Don't allow in-source builds. Keeps things nice and tidy
if( "${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_BINARY_DIR}" )
   message( FATAL_ERROR
      "In-source builds not allowed.\n"
      "Create a new directory and run cmake from there, i.e.:\n"
      "  mkdir build\n"
      "  cd build\n"
      "  cmake ..\n"
      "You will need to delete CMakeCache.txt and CMakeFiles from this directory to clean up."
   )
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#--------------------------------------
# fb-cpp location
find_package(fb-cpp CONFIG REQUIRED)
set(FBCPP_VERSION_STR "${fb-cpp_VERSION}")

# Upstream fb-cpp v1.0.0 left project(fb-cpp-main VERSION 0.0.2) in its
# CMakeLists.txt, so prebuilt or submodule fb-cppConfigVersion.cmake files
# may still report "0.0.2". Resolve the installed package version from vcpkg
# metadata or ports/fb-cpp/vcpkg.json when that placeholder is encountered.
if (NOT FBCPP_VERSION_STR OR FBCPP_VERSION_STR STREQUAL "0.0.2")
    foreach(_vcpkg_status_file
            "${VCPKG_INSTALLED_DIR}/vcpkg/status"
            "${_VCPKG_INSTALLED_DIR}/vcpkg/status"
            "${CMAKE_BINARY_DIR}/vcpkg_installed/vcpkg/status"
            "${CMAKE_SOURCE_DIR}/vcpkg_installed/vcpkg/status")
        if (EXISTS "${_vcpkg_status_file}")
            file(READ "${_vcpkg_status_file}" _vcpkg_status_contents)
            if (_vcpkg_status_contents MATCHES "Package: fb-cpp\r?\nVersion: ([0-9]+\\.[0-9]+\\.[0-9]+)")
                if (NOT CMAKE_MATCH_1 STREQUAL "0.0.2")
                    set(FBCPP_VERSION_STR "${CMAKE_MATCH_1}")
                    break()
                endif()
            endif()
        endif()
    endforeach()
endif()

if ((NOT FBCPP_VERSION_STR OR FBCPP_VERSION_STR STREQUAL "0.0.2")
    AND EXISTS "${CMAKE_SOURCE_DIR}/ports/fb-cpp/vcpkg.json")
    file(READ "${CMAKE_SOURCE_DIR}/ports/fb-cpp/vcpkg.json" _fbcpp_port_manifest)
    if (_fbcpp_port_manifest MATCHES "\"version(-semver)?\"[ \t]*:[ \t]*\"([0-9]+\\.[0-9]+\\.[0-9]+)\"")
        set(FBCPP_VERSION_STR "${CMAKE_MATCH_2}")
    endif()
endif()

if (NOT FBCPP_VERSION_STR)
    set(FBCPP_VERSION_STR "unknown")
endif()


#--------------------------------------
# wxWidgets location

if (WIN32)
	# On Windows we want the static build of wxWidgets
	set(wxWidgets_USE_STATIC ON)
endif (WIN32)

# Unicode support is always required
set(wxWidgets_USE_UNICODE ON)

# Find the wxWidgets library
# Try CONFIG mode first (vcpkg provides this), then fall back to standard FindwxWidgets.cmake
find_package(wxWidgets CONFIG QUIET COMPONENTS base core html xml aui stc adv net OPTIONAL_COMPONENTS webview)
if (wxWidgets_FOUND AND TARGET wx::base)
    message(STATUS "Found wxWidgets via CONFIG: ${wxWidgets_VERSION}")
    set(wxWidgets_LIBRARIES wx::base wx::core wx::html wx::xml wx::aui wx::stc wx::adv wx::net)
    if (TARGET wx::webview)
        list(APPEND wxWidgets_LIBRARIES wx::webview)
    endif()
    set(wxWidgets_FOUND_VIA_CONFIG ON)
else()
    message(STATUS "wxWidgets CONFIG not found, trying standard search")
    if (WIN32)
        set(wxWidgets_USE_STATIC ON)
        find_package(wxWidgets REQUIRED core base html xml aui stc adv net OPTIONAL_COMPONENTS webview)
    elseif (UNIX AND NOT APPLE)
        find_package(wxWidgets REQUIRED core base html xml aui stc adv net OPTIONAL_COMPONENTS webview)
    else()
        find_package(wxWidgets REQUIRED core base html xml aui stc adv net OPTIONAL_COMPONENTS webview)
    endif()
    set(wxWidgets_FOUND_VIA_CONFIG OFF)
endif()

if (wxWidgets_FOUND)
    message(STATUS "wxWidgets version : ${wxWidgets_VERSION_STRING}")
    if (NOT wxWidgets_FOUND_VIA_CONFIG)
        include(${wxWidgets_USE_FILE})
    endif()
endif()

#--------------------------------------
# Source files
set(SOURCEDIR src/) # Hold over from old build system, probably overkill, but doesn't hurt

# FlameRobin app source files
list(APPEND SOURCE_LIST
        ${SOURCEDIR}/addconstrainthandler.cpp
        ${SOURCEDIR}/databasehandler.cpp
        ${SOURCEDIR}/frprec.cpp
        ${SOURCEDIR}/frutils.cpp
        ${SOURCEDIR}/logger.cpp
        ${SOURCEDIR}/main.cpp
        ${SOURCEDIR}/MasterPassword.cpp
        ${SOURCEDIR}/SecretStore.cpp
        ${SOURCEDIR}/mcp/McpServer.cpp
        ${SOURCEDIR}/objectdescriptionhandler.cpp
        ${SOURCEDIR}/statementHistory.cpp
        ${SOURCEDIR}/config/Config.cpp
        ${SOURCEDIR}/config/DatabaseConfig.cpp
        ${SOURCEDIR}/config/LocaleManager.cpp
        ${SOURCEDIR}/config/LocalSettings.cpp
        ${SOURCEDIR}/config/PortableSettings.cpp
        ${SOURCEDIR}/engine/db/DatabaseFactory.cpp

        ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
        ${SOURCEDIR}/core/ArtProvider.cpp
        ${SOURCEDIR}/core/CodeTemplateProcessor.cpp
        ${SOURCEDIR}/core/FRDecimal.cpp
        ${SOURCEDIR}/core/FRError.cpp
        ${SOURCEDIR}/core/FRInt128.cpp
        ${SOURCEDIR}/core/FirebirdTypeUtils.cpp
        ${SOURCEDIR}/core/DataTransferHelper.cpp
        ${SOURCEDIR}/core/JsonExpressionHelper.cpp
        ${SOURCEDIR}/core/VectorHelper.cpp
        ${SOURCEDIR}/core/Observer.cpp
        ${SOURCEDIR}/core/ProgressIndicator.cpp
        ${SOURCEDIR}/core/StringUtils.cpp
        ${SOURCEDIR}/core/Subject.cpp
        ${SOURCEDIR}/core/TemplateProcessor.cpp
        ${SOURCEDIR}/core/URIProcessor.cpp
        ${SOURCEDIR}/core/Visitor.cpp
        ${SOURCEDIR}/engine/Benchmark.cpp
        ${SOURCEDIR}/engine/BenchmarkAnalyzer.cpp
        ${SOURCEDIR}/engine/BenchmarkCompare.cpp
        ${SOURCEDIR}/engine/BenchmarkHtml.cpp
        ${SOURCEDIR}/engine/BenchmarkResults.cpp
        ${SOURCEDIR}/engine/BenchmarkRunner.cpp
        ${SOURCEDIR}/engine/BenchmarkSql.cpp
        ${SOURCEDIR}/engine/BenchmarkSystemInfo.cpp
        ${SOURCEDIR}/engine/BenchmarkSystemReport.cpp
        ${SOURCEDIR}/engine/BenchmarkValues.cpp
        ${SOURCEDIR}/engine/MetadataLoader.cpp
        ${SOURCEDIR}/gui/AboutBox.cpp
        ${SOURCEDIR}/gui/AboutBoxPlugins.cpp
        ${SOURCEDIR}/gui/AdvancedMessageDialog.cpp
        ${SOURCEDIR}/gui/AdvancedSearchFrame.cpp
        ${SOURCEDIR}/gui/BackupFrame.cpp
        ${SOURCEDIR}/gui/BackupSchedulerDialog.cpp
        ${SOURCEDIR}/gui/BackupRestoreBaseFrame.cpp
        ${SOURCEDIR}/gui/BaseDialog.cpp
        ${SOURCEDIR}/gui/BaseFrame.cpp
        ${SOURCEDIR}/gui/BenchmarkCompareDialog.cpp
        ${SOURCEDIR}/gui/BenchmarkDialog.cpp
        ${SOURCEDIR}/gui/BenchmarkProgressPanel.cpp
        ${SOURCEDIR}/gui/BenchmarkReportPage.cpp
        ${SOURCEDIR}/gui/BenchmarkResultsView.cpp
        ${SOURCEDIR}/gui/CommandManager.cpp
        ${SOURCEDIR}/gui/ConfdefTemplateProcessor.cpp
        ${SOURCEDIR}/gui/ContextMenuMetadataItemVisitor.cpp
        ${SOURCEDIR}/gui/CreateIndexDialog.cpp
        ${SOURCEDIR}/gui/CreateSchemaDialog.cpp
        ${SOURCEDIR}/gui/CreateDockerFirebirdDialog.cpp
        ${SOURCEDIR}/gui/JsonFieldEditorDialog.cpp
        ${SOURCEDIR}/gui/VectorInstallerWizard.cpp
        ${SOURCEDIR}/gui/VectorDataEditorDialog.cpp
        ${SOURCEDIR}/gui/TemporalTableDialog.cpp
        ${SOURCEDIR}/gui/DatabaseRegistrationDialog.cpp
        ${SOURCEDIR}/gui/DatabaseMaintenanceDialog.cpp
        ${SOURCEDIR}/gui/DataExportDialog.cpp
        ${SOURCEDIR}/gui/DataImportDialog.cpp
        ${SOURCEDIR}/gui/DataGeneratorFrame.cpp
        ${SOURCEDIR}/gui/EditBlobDialog.cpp
        ${SOURCEDIR}/gui/EnvironmentMarker.cpp
        ${SOURCEDIR}/gui/EventWatcherFrame.cpp
        ${SOURCEDIR}/gui/ExecuteSql.cpp
        ${SOURCEDIR}/gui/ExecuteSqlFrame.cpp
        ${SOURCEDIR}/gui/ExecuteRoutineDialog.cpp
        ${SOURCEDIR}/gui/FieldPropertiesDialog.cpp
        ${SOURCEDIR}/gui/FindDialog.cpp
        ${SOURCEDIR}/gui/FRLayoutConfig.cpp
        ${SOURCEDIR}/gui/FRStyle.cpp
        ${SOURCEDIR}/gui/FRStyleManager.cpp
        ${SOURCEDIR}/gui/GUIURIHandlerHelper.cpp
        ${SOURCEDIR}/gui/HtmlHeaderMetadataItemVisitor.cpp
        ${SOURCEDIR}/gui/HtmlTemplateProcessor.cpp
        ${SOURCEDIR}/gui/InsertDialog.cpp
        ${SOURCEDIR}/gui/InsertParametersDialog.cpp
        ${SOURCEDIR}/gui/IsqlLauncher.cpp
        ${SOURCEDIR}/gui/MainFrame.cpp
        ${SOURCEDIR}/gui/MaintenanceFrame.cpp
        ${SOURCEDIR}/gui/MetadataItemPropertiesFrame.cpp
        ${SOURCEDIR}/gui/MultilineEnterDialog.cpp
        ${SOURCEDIR}/gui/PreferencesDialog.cpp
        ${SOURCEDIR}/gui/PreferencesDialogSettings.cpp
        ${SOURCEDIR}/gui/PreferencesDialogStyle.cpp
        ${SOURCEDIR}/gui/PrivilegesDialog.cpp
        ${SOURCEDIR}/gui/ProgressDialog.cpp
        ${SOURCEDIR}/gui/ReorderFieldsDialog.cpp
        ${SOURCEDIR}/gui/ReplicationStatusFrame.cpp
        ${SOURCEDIR}/gui/RestoreFrame.cpp
        ${SOURCEDIR}/gui/SchemaVisualizationFrame.cpp
        ${SOURCEDIR}/gui/SchemaHtmlGenerator.cpp
        ${SOURCEDIR}/gui/SchemaDiff.cpp
        ${SOURCEDIR}/gui/SchemaCompareDialog.cpp
        ${SOURCEDIR}/gui/SessionMonitorFrame.cpp
        ${SOURCEDIR}/gui/ServerRegistrationDialog.cpp
        ${SOURCEDIR}/gui/ServiceBaseFrame.cpp
        ${SOURCEDIR}/gui/ShortcutCustomizationDialog.cpp
        ${SOURCEDIR}/gui/ShutdownFrame.cpp
        ${SOURCEDIR}/gui/ShutdownStartupBaseFrame.cpp
        ${SOURCEDIR}/gui/SimpleHtmlFrame.cpp
        ${SOURCEDIR}/gui/StartupFrame.cpp
        ${SOURCEDIR}/gui/StatementHistoryDialog.cpp
        ${SOURCEDIR}/gui/StatsOutputCtrl.cpp
        ${SOURCEDIR}/gui/StatsOutputModel.cpp
        ${SOURCEDIR}/gui/StyleGuide.cpp
        ${SOURCEDIR}/gui/SystemPrivilegeMatrixDialog.cpp
        ${SOURCEDIR}/gui/UpdateChecker.cpp
        ${SOURCEDIR}/gui/UserDialog.cpp
        ${SOURCEDIR}/gui/UsernamePasswordDialog.cpp
        ${SOURCEDIR}/gui/controls/ControlUtils.cpp
        ${SOURCEDIR}/gui/controls/CompletionPopup.cpp
        ${SOURCEDIR}/gui/controls/DataGrid.cpp
        ${SOURCEDIR}/gui/controls/DataGridFilterUtils.cpp
        ${SOURCEDIR}/gui/controls/DataGridRowBuffer.cpp
        ${SOURCEDIR}/gui/controls/DataGridRows.cpp
        ${SOURCEDIR}/gui/controls/DataGridTable.cpp
        ${SOURCEDIR}/gui/controls/DBHTreeControl.cpp
        ${SOURCEDIR}/gui/controls/DndTextControls.cpp
        ${SOURCEDIR}/gui/controls/LogTextControl.cpp
        ${SOURCEDIR}/gui/controls/PrintableHtmlWindow.cpp
        ${SOURCEDIR}/gui/controls/TextControl.cpp
        ${SOURCEDIR}/metadata/CharacterSet.cpp
        ${SOURCEDIR}/metadata/Collation.cpp
        ${SOURCEDIR}/metadata/column.cpp
        ${SOURCEDIR}/metadata/constraints.cpp
        ${SOURCEDIR}/metadata/CreateDDLVisitor.cpp
        ${SOURCEDIR}/metadata/database.cpp
        ${SOURCEDIR}/metadata/domain.cpp
        ${SOURCEDIR}/metadata/exception.cpp
        ${SOURCEDIR}/metadata/function.cpp
        ${SOURCEDIR}/metadata/generator.cpp
        ${SOURCEDIR}/metadata/Index.cpp
        ${SOURCEDIR}/metadata/IndexDDL.cpp
        ${SOURCEDIR}/metadata/metadataitem.cpp
        ${SOURCEDIR}/metadata/MetadataItemCreateStatementVisitor.cpp
        ${SOURCEDIR}/metadata/MetadataItemDescriptionVisitor.cpp
        ${SOURCEDIR}/metadata/MetadataItemURIHandlerHelper.cpp
        ${SOURCEDIR}/metadata/MetadataItemVisitor.cpp
        ${SOURCEDIR}/metadata/MetadataTemplateCmdHandler.cpp
        ${SOURCEDIR}/metadata/MetadataTemplateManager.cpp
        ${SOURCEDIR}/metadata/package.cpp
        ${SOURCEDIR}/metadata/parameter.cpp
        ${SOURCEDIR}/metadata/privilege.cpp
        ${SOURCEDIR}/metadata/procedure.cpp
        ${SOURCEDIR}/metadata/publication.cpp
        ${SOURCEDIR}/metadata/relation.cpp
        ${SOURCEDIR}/metadata/role.cpp
        ${SOURCEDIR}/metadata/root.cpp
        ${SOURCEDIR}/metadata/RoutineHelper.cpp
        ${SOURCEDIR}/metadata/schema.cpp
        ${SOURCEDIR}/metadata/SchemaRefactoringHelper.cpp
        ${SOURCEDIR}/metadata/TemporalTableHelper.cpp
        ${SOURCEDIR}/metadata/server.cpp
        ${SOURCEDIR}/metadata/table.cpp
        ${SOURCEDIR}/metadata/trigger.cpp
        ${SOURCEDIR}/metadata/User.cpp
        ${SOURCEDIR}/metadata/view.cpp
        ${SOURCEDIR}/sql/Identifier.cpp
        ${SOURCEDIR}/sql/IncompleteStatement.cpp
        ${SOURCEDIR}/sql/MultiStatement.cpp
        ${SOURCEDIR}/sql/SelectStatement.cpp
        ${SOURCEDIR}/sql/SqlStatement.cpp
        ${SOURCEDIR}/sql/SqlTokenizer.cpp
        ${SOURCEDIR}/sql/SqlFormatter.cpp
        ${SOURCEDIR}/sql/StatementBuilder.cpp
)
list(APPEND HEADER_LIST
        ${SOURCEDIR}/frutils.h
        ${SOURCEDIR}/frversion.h
        ${SOURCEDIR}/Isaac.h
        ${SOURCEDIR}/logger.h
        ${SOURCEDIR}/main.h
        ${SOURCEDIR}/MasterPassword.h
        ${SOURCEDIR}/SecretStore.h
        ${SOURCEDIR}/revisioninfo.h
        ${SOURCEDIR}/statementHistory.h
        ${SOURCEDIR}/config/Config.h
        ${SOURCEDIR}/config/DatabaseConfig.h
        ${SOURCEDIR}/config/LocaleManager.h
        ${SOURCEDIR}/config/LocalSettings.h
        ${SOURCEDIR}/config/PortableSettings.h
        ${SOURCEDIR}/engine/db/DatabaseBackend.h
        ${SOURCEDIR}/engine/db/IDatabase.h
        ${SOURCEDIR}/engine/db/ITransaction.h
        ${SOURCEDIR}/engine/db/IStatement.h
        ${SOURCEDIR}/engine/db/IService.h
        ${SOURCEDIR}/engine/db/DatabaseFactory.h

        ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.h
        ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.h
        ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.h
        ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.h
        ${SOURCEDIR}/core/ArtProvider.h
        ${SOURCEDIR}/core/CodeTemplateProcessor.h
        ${SOURCEDIR}/core/DataTransferHelper.h
        ${SOURCEDIR}/core/FRDecimal.h
        ${SOURCEDIR}/core/FRError.h
        ${SOURCEDIR}/core/FRInt128.h
        ${SOURCEDIR}/core/ObjectWithHandle.h
        ${SOURCEDIR}/core/Observer.h
        ${SOURCEDIR}/core/ProcessableObject.h
        ${SOURCEDIR}/core/ProgressIndicator.h
        ${SOURCEDIR}/core/StringUtils.h
        ${SOURCEDIR}/core/Subject.h
        ${SOURCEDIR}/core/TemplateProcessor.h
        ${SOURCEDIR}/core/URIProcessor.h
        ${SOURCEDIR}/core/Visitor.h
        ${SOURCEDIR}/engine/Benchmark.h
        ${SOURCEDIR}/engine/BenchmarkResults.h
        ${SOURCEDIR}/engine/BenchmarkRunner.h
        ${SOURCEDIR}/engine/BenchmarkSystemInfo.h
        ${SOURCEDIR}/engine/MetadataLoader.h
        ${SOURCEDIR}/gui/AboutBox.h
        ${SOURCEDIR}/gui/AboutBoxPlugins.h
        ${SOURCEDIR}/gui/AdvancedMessageDialog.h
        ${SOURCEDIR}/gui/AdvancedSearchFrame.h
        ${SOURCEDIR}/gui/BackupFrame.h
        ${SOURCEDIR}/gui/BackupRestoreBaseFrame.h
        ${SOURCEDIR}/gui/BaseDialog.h
        ${SOURCEDIR}/gui/BaseFrame.h
        ${SOURCEDIR}/gui/BenchmarkCompareDialog.h
        ${SOURCEDIR}/gui/BenchmarkDialog.h
        ${SOURCEDIR}/gui/BenchmarkProgressPanel.h
        ${SOURCEDIR}/gui/BenchmarkReportPage.h
        ${SOURCEDIR}/gui/BenchmarkResultsView.h
        ${SOURCEDIR}/gui/CommandIds.h
        ${SOURCEDIR}/gui/CommandManager.h
        ${SOURCEDIR}/gui/ConfdefTemplateProcessor.h
        ${SOURCEDIR}/gui/ContextMenuMetadataItemVisitor.h
        ${SOURCEDIR}/gui/CreateIndexDialog.h
        ${SOURCEDIR}/gui/CreateDockerFirebirdDialog.h
        ${SOURCEDIR}/gui/DatabaseRegistrationDialog.h
        ${SOURCEDIR}/gui/DataExportDialog.h
        ${SOURCEDIR}/gui/DataImportDialog.h
        ${SOURCEDIR}/gui/DataGeneratorFrame.h
        ${SOURCEDIR}/gui/EditBlobDialog.h
        ${SOURCEDIR}/gui/EmbeddedContents.h
        ${SOURCEDIR}/gui/EnvironmentMarker.h
        ${SOURCEDIR}/gui/EventWatcherFrame.h
        ${SOURCEDIR}/gui/ExecuteSql.h
        ${SOURCEDIR}/gui/ExecuteSqlFrame.h
        ${SOURCEDIR}/gui/FieldPropertiesDialog.h
        ${SOURCEDIR}/gui/FindDialog.h
        ${SOURCEDIR}/gui/FRLayoutConfig.h
        ${SOURCEDIR}/gui/FRStyle.h
        ${SOURCEDIR}/gui/FRStyleManager.h
        ${SOURCEDIR}/gui/GUIURIHandlerHelper.h
        ${SOURCEDIR}/gui/HtmlHeaderMetadataItemVisitor.h
        ${SOURCEDIR}/gui/HtmlTemplateProcessor.h
        ${SOURCEDIR}/gui/InsertDialog.h
        ${SOURCEDIR}/gui/InsertParametersDialog.h
        ${SOURCEDIR}/gui/IsqlLauncher.h
        ${SOURCEDIR}/gui/MainFrame.h
        ${SOURCEDIR}/gui/MetadataItemPropertiesFrame.h
        ${SOURCEDIR}/gui/MultilineEnterDialog.h
        ${SOURCEDIR}/gui/PreferencesDialog.h
        ${SOURCEDIR}/gui/PreferencesDialogStyle.h
        ${SOURCEDIR}/gui/PrivilegesDialog.h
        ${SOURCEDIR}/gui/PropertiesPaneHost.h
        ${SOURCEDIR}/gui/ProgressDialog.h
        ${SOURCEDIR}/gui/ReorderFieldsDialog.h
        ${SOURCEDIR}/gui/ReplicationStatusFrame.h
        ${SOURCEDIR}/gui/RestoreFrame.h
        ${SOURCEDIR}/gui/SchemaVisualizationFrame.h
        ${SOURCEDIR}/gui/SchemaHtmlGenerator.h
        ${SOURCEDIR}/gui/ServerRegistrationDialog.h
        ${SOURCEDIR}/gui/ServiceBaseFrame.h
        ${SOURCEDIR}/gui/ShortcutCustomizationDialog.h
        ${SOURCEDIR}/gui/ShutdownFrame.h
        ${SOURCEDIR}/gui/ShutdownStartupBaseFrame.h
        ${SOURCEDIR}/gui/SimpleHtmlFrame.h
        ${SOURCEDIR}/gui/StartupFrame.h
        ${SOURCEDIR}/gui/StatementHistoryDialog.h
        ${SOURCEDIR}/gui/StatsOutputCtrl.h
        ${SOURCEDIR}/gui/StatsOutputModel.h
        ${SOURCEDIR}/gui/SqlEditorHost.h
        ${SOURCEDIR}/gui/StyleGuide.h
        ${SOURCEDIR}/gui/TreeActivateAction.h
        ${SOURCEDIR}/gui/UpdateChecker.h
        ${SOURCEDIR}/gui/UserDialog.h
        ${SOURCEDIR}/gui/UsernamePasswordDialog.h
        ${SOURCEDIR}/gui/controls/ControlUtils.h
        ${SOURCEDIR}/gui/controls/CompletionListSettings.h
        ${SOURCEDIR}/gui/controls/CompletionPopup.h
        ${SOURCEDIR}/gui/controls/CompletionPopupUtils.h
        ${SOURCEDIR}/gui/controls/DataGrid.h
        ${SOURCEDIR}/gui/controls/DataGridFilterUtils.h
        ${SOURCEDIR}/gui/controls/DataGridRowBuffer.h
        ${SOURCEDIR}/gui/controls/DataGridRows.h
        ${SOURCEDIR}/gui/controls/DataGridTable.h
        ${SOURCEDIR}/gui/controls/DBHTreeControl.h
        ${SOURCEDIR}/gui/controls/DndTextControls.h
        ${SOURCEDIR}/gui/controls/LogTextControl.h
        ${SOURCEDIR}/gui/controls/PrintableHtmlWindow.h
        ${SOURCEDIR}/gui/controls/TextControl.h
        ${SOURCEDIR}/metadata/CharacterSet.h
        ${SOURCEDIR}/metadata/Collation.h
        ${SOURCEDIR}/metadata/collection.h
        ${SOURCEDIR}/metadata/column.h
        ${SOURCEDIR}/metadata/constraints.h
        ${SOURCEDIR}/metadata/CreateDDLVisitor.h
        ${SOURCEDIR}/metadata/database.h
        ${SOURCEDIR}/metadata/domain.h
        ${SOURCEDIR}/metadata/exception.h
        ${SOURCEDIR}/metadata/function.h
        ${SOURCEDIR}/metadata/generator.h
        ${SOURCEDIR}/metadata/Index.h
        ${SOURCEDIR}/metadata/IndexDDL.h
        ${SOURCEDIR}/metadata/MetadataClasses.h
        ${SOURCEDIR}/metadata/metadataitem.h
        ${SOURCEDIR}/metadata/MetadataItemCreateStatementVisitor.h
        ${SOURCEDIR}/metadata/MetadataItemDescriptionVisitor.h
        ${SOURCEDIR}/metadata/MetadataItemURIHandlerHelper.h
        ${SOURCEDIR}/metadata/MetadataItemVisitor.h
        ${SOURCEDIR}/metadata/MetadataTemplateManager.h
        ${SOURCEDIR}/metadata/package.h
        ${SOURCEDIR}/metadata/parameter.h
        ${SOURCEDIR}/metadata/privilege.h
        ${SOURCEDIR}/metadata/procedure.h
        ${SOURCEDIR}/metadata/relation.h
        ${SOURCEDIR}/metadata/role.h
        ${SOURCEDIR}/metadata/root.h
        ${SOURCEDIR}/metadata/server.h
        ${SOURCEDIR}/metadata/table.h
        ${SOURCEDIR}/metadata/trigger.h
        ${SOURCEDIR}/metadata/User.h
        ${SOURCEDIR}/metadata/view.h
        ${SOURCEDIR}/sql/Identifier.h
        ${SOURCEDIR}/sql/IncompleteStatement.h
        ${SOURCEDIR}/sql/MultiStatement.h
        ${SOURCEDIR}/sql/SelectStatement.h
        ${SOURCEDIR}/sql/SqlExecutionWorker.h
        ${SOURCEDIR}/sql/SqlStatement.h
        ${SOURCEDIR}/sql/SqlTokenizer.h
        ${SOURCEDIR}/sql/SqlFormatter.h
        ${SOURCEDIR}/sql/StatementBuilder.h
)



#--------------------------------------
# Platform specific options

if (WIN32)
	# Windows specific details
	list(APPEND SOURCE_LIST
		${SOURCEDIR}/gui/msw/StyleGuideMSW.cpp
	)
	list(APPEND RESOURCE_LIST
		res/flamerobin.rc
	)
	add_definitions(-DWINVER=0x0a00 -D_WIN32_WINNT=0x0a00 -DWIN32_LEAN_AND_MEAN)

	if (MSVC)
		# Visual Studio specific stuff
    add_compile_options(/MP)
	endif (MSVC)

	# Create the revision include file
	execute_process(
		COMMAND update-revision-info.cmd
		WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	)
    list(APPEND FR_LIBS ws2_32 mswsock shlwapi version advapi32 gdi32 user32 comctl32 comdlg32 shell32 ole32 oleaut32 uuid imm32 msimg32 winmm uxtheme rpcrt4 winspool)
    add_definitions(-DPCRE2_STATIC)

    # When using vcpkg and static linking, we need to explicitly link some wxWidgets dependencies
    # that are not always automatically pulled in by find_package(wxWidgets).
    include(SelectLibraryConfigurations)

    set(FR_VCPKG_LIB_HINT "")
    if (VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)
        set(FR_VCPKG_LIB_HINT HINTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib")
        set(FR_VCPKG_DEBUG_LIB_HINT HINTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/lib")
        link_directories("${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib/manual-link")
        link_directories("${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/lib/manual-link")
    endif()

    # pcre2
    find_package(pcre2 CONFIG REQUIRED)
    if (TARGET pcre2::pcre2-16)
        message(STATUS "Using vcpkg pcre2::pcre2-16 target")
        list(APPEND FR_LIBS pcre2::pcre2-16)
    else()
        find_library(PCRE2_RELEASE NAMES pcre2-16 pcre2-16-static wxpcre2 wxpcre2-static ${FR_VCPKG_LIB_HINT})
        find_library(PCRE2_DEBUG NAMES pcre2-16d pcre2-16-staticd wxpcre2d wxpcre2-staticd ${FR_VCPKG_DEBUG_LIB_HINT})
        select_library_configurations(PCRE2)
        if (PCRE2_LIBRARY)
            message(STATUS "Found PCRE2 library: ${PCRE2_LIBRARY}")
            list(APPEND FR_LIBS ${PCRE2_LIBRARY})
        endif()
    endif()
    
    # Lexilla
    find_package(lexilla CONFIG QUIET)
    if (TARGET lexilla::lexilla)
        message(STATUS "Using vcpkg lexilla::lexilla target")
        list(APPEND FR_LIBS lexilla::lexilla)
    else()
        find_library(LEXILLA_RELEASE NAMES Lexilla lexilla wxlexilla wxlexilla-static ${FR_VCPKG_LIB_HINT})
        find_library(LEXILLA_DEBUG NAMES Lexillad lexillad wxlexillad wxlexillad-static ${FR_VCPKG_DEBUG_LIB_HINT})
        select_library_configurations(LEXILLA)
        if (LEXILLA_LIBRARY)
            message(STATUS "Found Lexilla library: ${LEXILLA_LIBRARY}")
            list(APPEND FR_LIBS ${LEXILLA_LIBRARY})
        endif()
    endif()

    # Scintilla
    find_package(scintilla CONFIG QUIET)
    if (TARGET scintilla::scintilla)
        message(STATUS "Using vcpkg scintilla::scintilla target")
        list(APPEND FR_LIBS scintilla::scintilla)
    else()
        find_library(SCINTILLA_RELEASE NAMES Scintilla scintilla wxscintilla wxscintilla-static ${FR_VCPKG_LIB_HINT})
        find_library(SCINTILLA_DEBUG NAMES Scintillad scintillad wxscintillad wxscintillad-static ${FR_VCPKG_DEBUG_LIB_HINT})
        select_library_configurations(SCINTILLA)
        if (SCINTILLA_LIBRARY)
            message(STATUS "Found Scintilla library: ${SCINTILLA_LIBRARY}")
            list(APPEND FR_LIBS ${SCINTILLA_LIBRARY})
        endif()
    endif()

    # WebView2 (required for wxWebView on Windows)
    find_library(WEBVIEW2_RELEASE NAMES WebView2LoaderStatic ${FR_VCPKG_LIB_HINT} PATH_SUFFIXES manual-link)
    find_library(WEBVIEW2_DEBUG NAMES WebView2LoaderStatic ${FR_VCPKG_DEBUG_LIB_HINT} PATH_SUFFIXES manual-link)
    select_library_configurations(WEBVIEW2)
    if (WEBVIEW2_LIBRARY)
        message(STATUS "Found WebView2 library: ${WEBVIEW2_LIBRARY}")
        list(APPEND FR_LIBS ${WEBVIEW2_LIBRARY})
    endif()

    if (WEBVIEW2_RELEASE)
        get_filename_component(WEBVIEW2_LINK_DIR "${WEBVIEW2_RELEASE}" DIRECTORY)
        link_directories("$<$<CONFIG:Release>:${WEBVIEW2_LINK_DIR}>")
        link_directories("$<$<CONFIG:RelWithDebInfo>:${WEBVIEW2_LINK_DIR}>")
        link_directories("$<$<CONFIG:MinSizeRel>:${WEBVIEW2_LINK_DIR}>")
        if (NOT WEBVIEW2_DEBUG)
            link_directories("$<$<CONFIG:Debug>:${WEBVIEW2_LINK_DIR}>")
        endif()
    endif()
    if (WEBVIEW2_DEBUG)
        get_filename_component(WEBVIEW2_DEBUG_LINK_DIR "${WEBVIEW2_DEBUG}" DIRECTORY)
        link_directories("$<$<CONFIG:Debug>:${WEBVIEW2_DEBUG_LINK_DIR}>")
        if (NOT WEBVIEW2_RELEASE)
            link_directories("$<$<CONFIG:Release>:${WEBVIEW2_DEBUG_LINK_DIR}>")
            link_directories("$<$<CONFIG:RelWithDebInfo>:${WEBVIEW2_DEBUG_LINK_DIR}>")
            link_directories("$<$<CONFIG:MinSizeRel>:${WEBVIEW2_DEBUG_LINK_DIR}>")
        endif()
    endif()
    
    message(STATUS "Final FR_LIBS on Windows: ${FR_LIBS}")
endif (WIN32)

if (UNIX AND NOT APPLE)
	# UNIX (Linux) specific details
	list(APPEND SOURCE_LIST
		${SOURCEDIR}/gui/gtk/StyleGuideGTK.cpp
	)
	add_definitions(-DFR_INSTALL_PREFIX="${CMAKE_INSTALL_PREFIX}")

	find_package(firebird REQUIRED)
	# Need to link the fbclient lib in *nix systems
	list(APPEND FR_LIBS firebird::firebird -ldl)

	include(CheckCXXSourceCompiles)
	check_cxx_source_compiles("
int main() {
    __int128 x;
    return 0;
}
" HAVE_INT128)

	if (HAVE_INT128)
		add_definitions(-DHAVE_INT128)
	endif()

	check_cxx_source_compiles("
#include <decimal/decimal>
int main() {
    std::decimal::decimal128 x;
    return 0;
}
" HAVE_DECIMAL128)

	if (HAVE_DECIMAL128)
		add_definitions(-DHAVE_DECIMAL128)
	endif()

	# Create the revision include file
	execute_process(
		COMMAND "${CMAKE_SOURCE_DIR}/update-revision-info.sh"
		WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	)

	# Util script to help run FR in build dir
	file(COPY utils/run_flamerobin.sh  DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
endif (UNIX AND NOT APPLE)

if(APPLE)
	# MacOS specific stuff
	# TODO: Untested, if any Mac devs want to check, please get in touch
	message(WARNING "MacOS build is untested.\n"
	                "Please get in contact to tell us of your results.")
        set(FR_FIREBIRD_HINT_DIRS
                "/Library/Frameworks/Firebird.framework/Resources/lib"
                "/Library/Frameworks/Firebird.framework/Libraries"
                "/opt/homebrew/lib"
                "/usr/local/lib"
        )
        find_library(FBCLIENT_LIBRARY
                NAMES fbclient libfbclient
                HINTS ${FR_FIREBIRD_HINT_DIRS}
        )
        if (FBCLIENT_LIBRARY)
                message(STATUS "Using Firebird client library: ${FBCLIENT_LIBRARY}")
                list(APPEND FR_LIBS ${FBCLIENT_LIBRARY})
                get_filename_component(FBCLIENT_LIBRARY_DIR ${FBCLIENT_LIBRARY} DIRECTORY)
                list(APPEND FR_RPATHS ${FBCLIENT_LIBRARY_DIR})
        else ()
                message(FATAL_ERROR "Could not find libfbclient on macOS. Set CMAKE_PREFIX_PATH or FBLIB to a valid Firebird client location.")
        endif ()
        
    list(APPEND SOURCE_LIST
        ${SOURCEDIR}/gui/mac/StyleGuideMAC.cpp
    )

    add_definitions(-DFR_INSTALL_PREFIX="${CMAKE_INSTALL_PREFIX}")
 
    # Create the revision include file
    execute_process(
        COMMAND "${CMAKE_SOURCE_DIR}/update-revision-info.sh"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    )

    # Util script to help run FR in build dir
    file(COPY utils/run_flamerobin.sh  DESTINATION ${CMAKE_CURRENT_BINARY_DIR})

    # Helper function for adding resource files
    function(add_resources VAR SOURCE_PATH DESTINATION PATTERN)
            file(GLOB_RECURSE _LIST CONFIGURE_DEPENDS ${SOURCE_PATH}/${PATTERN})
            foreach (RESOURCE ${_LIST})
                    get_filename_component(_PARENT ${RESOURCE} DIRECTORY)
                    if (${_PARENT} STREQUAL ${SOURCE_PATH})
                    set(_DESTINATION ${DESTINATION})
                    else ()
                    file(RELATIVE_PATH _DESTINATION ${SOURCE_PATH} ${_PARENT})
                    set(_DESTINATION ${DESTINATION}/${_DESTINATION})
                    endif ()
                    set_property(SOURCE ${RESOURCE} PROPERTY MACOSX_PACKAGE_LOCATION ${_DESTINATION})
            endforeach (RESOURCE)
            set(${VAR} ${_LIST} PARENT_SCOPE)
    endfunction()

    # Add resources
    add_resources(HTML_TEMPLATES ${CMAKE_SOURCE_DIR}/html-templates SharedSupport/html-templates *)
    add_resources(CONF_DEFS ${CMAKE_SOURCE_DIR}/conf-defs SharedSupport/conf-defs *)
    add_resources(DOCS ${CMAKE_SOURCE_DIR}/docs SharedSupport/docs *)
    add_resources(SYS_TEMPLATES ${CMAKE_SOURCE_DIR}/sys-templates SharedSupport/sys-templates *)
    add_resources(CODE_TEMPLATES ${CMAKE_SOURCE_DIR}/code-templates SharedSupport/code-templates *)
    add_resources(ICON ${CMAKE_SOURCE_DIR}/res Resources flamerobin.icns)
    add_resources(XML_STYLES ${CMAKE_SOURCE_DIR}/xml-styles SharedSupport/xml-styles *)
    add_resources(SVG_IMAGES ${CMAKE_SOURCE_DIR}/res/svg SharedSupport/images/svg *)
    add_resources(SVG_CLASSIC_IMAGES ${CMAKE_SOURCE_DIR}/res/svg_classic SharedSupport/images/svg_classic *)

    set(RESOURCE_FILES_MAC
            ${HTML_TEMPLATES}
            ${CONF_DEFS}
            ${DOCS}
            ${SYS_TEMPLATES}
            ${CODE_TEMPLATES}
            ${ICON}
			${XML_STYLES}
			${SVG_IMAGES}
			${SVG_CLASSIC_IMAGES}
    )

endif (APPLE)

# Organize Visual Studio projects (possibly others so it's outside the WIN32 section)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/${SOURCEDIR} PREFIX "Source Files" FILES ${SOURCE_LIST})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/${SOURCEDIR} PREFIX "Header Files" FILES ${HEADER_LIST})
source_group("Resource Files" FILES ${RESOURCE_LIST})

set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT flamerobin)



#--------------------------------------
# FlameRobin app
include_directories(BEFORE src res)

if (NOT APPLE)
    add_executable(${PROJECT_NAME} WIN32 ${SOURCE_LIST} ${HEADER_LIST} ${RESOURCE_LIST})
    if (WIN32)
        if (MSVC)
            target_link_options(${PROJECT_NAME} PRIVATE "/MANIFEST:NO")
            set_target_properties(${PROJECT_NAME} PROPERTIES 
                GENERATE_MANIFEST OFF
                VS_DPI_AWARE "PerMonitor"
            )
        endif (MSVC)
    endif (WIN32)
endif (NOT APPLE)

#--------------------------------------
# Copy template files to build location so we can run in debugger
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/html-templates DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/code-templates DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/sys-templates  DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/conf-defs  DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/xml-styles  DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/res/svg DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/images)
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/res/svg_classic DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/images)


if (APPLE)
    add_executable(${PROJECT_NAME} MACOSX_BUNDLE ${SOURCE_LIST} ${HEADER_LIST} ${RESOURCE_FILES_MAC})

    string(TIMESTAMP CURYEAR "%Y")
    set_target_properties(${PROJECT_NAME} PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_BUNDLE_NAME "FlameRobin"
            MACOSX_BUNDLE_BUNDLE_IDENTIFIER "org.flamerobin"
            MACOSX_BUNDLE_COPYRIGHT "Copyright 2004-${CURYEAR} FlameRobin Team"
            MACOSX_BUNDLE_ICON_FILE "flamerobin.icns"
            MACOSX_BUNDLE_INFO_STRING "FlameRobin, Copyright 2004-${CURYEAR} FlameRobin Team"
    )

    # The Firebird client of vcpkg is copied into the app, but not the ICU
    # libraries that it loads at run time. The client of the Firebird package
    # has its own ones.
    if (ENABLE_VCPKG AND FBCLIENT_LIBRARY MATCHES "vcpkg_installed")
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND "${CMAKE_SOURCE_DIR}/utils/bundle-macos-icu.sh"
                "${FBCLIENT_LIBRARY_DIR}"
                "$<TARGET_BUNDLE_CONTENT_DIR:${PROJECT_NAME}>/Frameworks"
            VERBATIM
        )
    endif ()
endif (APPLE)

find_package(nlohmann_json CONFIG QUIET)
if (NOT nlohmann_json_FOUND)
    find_package(nlohmann_json QUIET)
endif ()
if (TARGET nlohmann_json::nlohmann_json)
    list(APPEND FR_LIBS nlohmann_json::nlohmann_json)
endif ()

if (ENABLE_VCPKG)
    find_package(Boost REQUIRED COMPONENTS filesystem)
    list(APPEND FR_LIBS Boost::filesystem)
    if (WIN32)
        find_package(crashpad CONFIG REQUIRED)
        list(APPEND FR_LIBS crashpad::crashpad)
    endif ()
else ()
    find_package(Boost QUIET COMPONENTS filesystem)
    if (TARGET Boost::filesystem)
        list(APPEND FR_LIBS Boost::filesystem)
    elseif (FR_BOOST_FILESYSTEM_LIBRARY)
        list(APPEND FR_LIBS "${FR_BOOST_FILESYSTEM_LIBRARY}")
    endif ()
endif ()

target_precompile_headers(${PROJECT_NAME} PRIVATE <wx/wx.h> <fb-cpp/fb-cpp.h>)

target_link_libraries(${PROJECT_NAME} fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
target_compile_definitions(${PROJECT_NAME} PRIVATE FBCPP_VERSION="${FBCPP_VERSION_STR}")

if (ENABLE_VCPKG AND WIN32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE FR_USE_CRASHPAD)
    if (NOT VCPKG_TARGET_TRIPLET)
        set(VCPKG_TARGET_TRIPLET "x64-windows")
    endif()
    find_program(CRASHPAD_HANDLER_EXE
        NAMES crashpad_handler
        PATHS
            "${CMAKE_SOURCE_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}/tools/crashpad"
            "${CMAKE_SOURCE_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}/tools"
            "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}/tools/crashpad"
            "${CMAKE_BINARY_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}/tools"
        NO_DEFAULT_PATH
    )
    if (CRASHPAD_HANDLER_EXE)
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CRASHPAD_HANDLER_EXE}"
            $<TARGET_FILE_DIR:${PROJECT_NAME}>
        )
    else()
        message(WARNING "crashpad_handler.exe not found! Dumps might not be writeable.")
    endif()
endif()

# Unit tests.  Packaging builds (.deb, Snap, Flatpak, CodeQL) turn them off
# with -DBUILD_TESTING=OFF: they compile ~700 extra objects.
option(BUILD_TESTING "Build the unit tests" ON)
if (BUILD_TESTING)
enable_testing()
add_executable(index_ddl_test
    ${SOURCEDIR}/metadata/IndexDDLTest.cpp
    ${SOURCEDIR}/metadata/IndexDDL.cpp
)
target_compile_definitions(index_ddl_test PRIVATE FR_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(index_ddl_test ${wxWidgets_LIBRARIES})
add_test(NAME index_ddl_test COMMAND index_ddl_test)

# Common source files shared by the SQL parsing tests.
# TestStringUtils.cpp provides a minimal wx2std() stub so that FRError.cpp
# links without dragging in the full Database / IBPP symbol chain.
set(SQL_TEST_COMMON_SOURCES
    ${SOURCEDIR}/sql/SqlTokenizer.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/sql/TestStringUtils.cpp
)

# Sources for tests that need to stub out heavy dependencies like Database
set(SQL_TEST_STUB_SOURCES
    ${SOURCEDIR}/sql/TestStubs.cpp
    ${SOURCEDIR}/sql/SqlTokenizer.cpp
    ${SOURCEDIR}/sql/Identifier.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/Visitor.cpp
    ${SOURCEDIR}/sql/TestStringUtils.cpp
)

add_executable(multi_statement_test
    ${SOURCEDIR}/sql/MultiStatementTest.cpp
    ${SOURCEDIR}/sql/MultiStatement.cpp
    ${SQL_TEST_COMMON_SOURCES}
)
target_link_libraries(multi_statement_test ${wxWidgets_LIBRARIES})
add_test(NAME multi_statement_test COMMAND multi_statement_test)

add_executable(sql_tokenizer_test
    ${SOURCEDIR}/sql/SqlTokenizerTest.cpp
    ${SQL_TEST_COMMON_SOURCES}
)
target_link_libraries(sql_tokenizer_test ${wxWidgets_LIBRARIES})
add_test(NAME sql_tokenizer_test COMMAND sql_tokenizer_test)

add_executable(sql_formatter_test
    ${SOURCEDIR}/sql/SqlFormatterTest.cpp
    ${SOURCEDIR}/sql/SqlFormatter.cpp
    ${SQL_TEST_COMMON_SOURCES}
)
target_link_libraries(sql_formatter_test ${wxWidgets_LIBRARIES})
add_test(NAME sql_formatter_test COMMAND sql_formatter_test)


add_executable(merge_repro_test
    ${SOURCEDIR}/sql/MERGE_Repro.cpp
    ${SOURCEDIR}/sql/SqlStatement.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(merge_repro_test ${wxWidgets_LIBRARIES})
add_test(NAME merge_repro_test COMMAND merge_repro_test)

add_executable(incomplete_statement_test
    ${SOURCEDIR}/sql/IncompleteStatementTest.cpp
    ${SOURCEDIR}/sql/IncompleteStatement.cpp
    ${SOURCEDIR}/sql/MultiStatement.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(incomplete_statement_test ${wxWidgets_LIBRARIES})
add_test(NAME incomplete_statement_test COMMAND incomplete_statement_test)

# Regression test for issue #715 (Global Temporary Table: new index not showing up in UI).
add_executable(gtt_index_test
    ${SOURCEDIR}/metadata/GTTIndexTest.cpp
    ${SOURCEDIR}/sql/SqlStatement.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(gtt_index_test ${wxWidgets_LIBRARIES})
add_test(NAME gtt_index_test COMMAND gtt_index_test)

# Regression test for issue #798 (SqlStatement bug on trigger creation and RECREATE TRIGGER).
add_executable(sql_statement_trigger_test
    ${SOURCEDIR}/sql/SqlStatementTriggerTest.cpp
    ${SOURCEDIR}/sql/SqlStatement.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(sql_statement_trigger_test ${wxWidgets_LIBRARIES})
add_test(NAME sql_statement_trigger_test COMMAND sql_statement_trigger_test)

# Regression test for issue #717 (Database properties form refreshing via Ctrl+R / F5).
add_executable(database_properties_refresh_test
    ${SOURCEDIR}/metadata/DatabasePropertiesRefreshTest.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(database_properties_refresh_test ${wxWidgets_LIBRARIES})
add_test(NAME database_properties_refresh_test COMMAND database_properties_refresh_test)



# Regression test for issue #721: a database registered with its own
# "Client library" must get that library, not the one loaded by whichever
# database connected first.
add_executable(fbcpp_client_cache_test
    ${SOURCEDIR}/engine/db/fbcpp/FbCppClientCacheTest.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp

    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(fbcpp_client_cache_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME fbcpp_client_cache_test COMMAND fbcpp_client_cache_test)

# The client must find its ICU libraries. On Windows they come with the
# Firebird client that is added to the packages, not with the one of vcpkg.
if (NOT WIN32)
    add_executable(time_zone_name_test
        ${SOURCEDIR}/engine/db/fbcpp/TimeZoneNameTest.cpp
        ${SOURCEDIR}/engine/db/DatabaseFactory.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
        ${SOURCEDIR}/core/FRError.cpp
        ${SOURCEDIR}/core/FRInt128.cpp
        ${SOURCEDIR}/core/FRDecimal.cpp
        ${SOURCEDIR}/core/StringUtils.cpp
    )
    target_link_libraries(time_zone_name_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
    add_test(NAME time_zone_name_test COMMAND time_zone_name_test)
endif ()

add_executable(dal_types_test
    ${SOURCEDIR}/engine/db/DalTypesTest.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp

    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(dal_types_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME dal_types_test COMMAND dal_types_test)

# Regression test for issue #78 (EXECUTE BLOCK / Selectable SP emitting
# internal RDB$xxx domain names instead of actual datatypes).
# Tests the system-domain classification predicate (name prefix check) that
# drives Parameter::getTypeOf() and Procedure::getAlterSql().
add_executable(domain_is_system_test
    ${SOURCEDIR}/metadata/DomainIsSystemTest.cpp
)
target_link_libraries(domain_is_system_test ${wxWidgets_LIBRARIES})
add_test(NAME domain_is_system_test COMMAND domain_is_system_test)

add_executable(trigger_alter_test
    ${SOURCEDIR}/metadata/TriggerAlterTest.cpp
)
target_link_libraries(trigger_alter_test ${wxWidgets_LIBRARIES})
add_test(NAME trigger_alter_test COMMAND trigger_alter_test)

add_executable(udf_cstring_length_test
    ${SOURCEDIR}/metadata/UdfCstringLengthTest.cpp
)
target_link_libraries(udf_cstring_length_test ${wxWidgets_LIBRARIES})
add_test(NAME udf_cstring_length_test COMMAND udf_cstring_length_test)


# Regression test for issue #436 (fatal crash when dropping a trigger).
# Tests the Observer/Subject subjectRemoved() contract: observers must
# receive subjectRemoved() when a Subject is destroyed so they can clear
# any raw pointer they hold to it.
add_executable(subject_observer_test
    ${SOURCEDIR}/core/SubjectObserverTest.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
)
target_link_libraries(subject_observer_test ${wxWidgets_LIBRARIES})
add_test(NAME subject_observer_test COMMAND subject_observer_test)

add_executable(command_manager_test
    ${SOURCEDIR}/gui/CommandManagerTest.cpp
    ${SOURCEDIR}/gui/CommandManager.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/sql/TestStringUtils.cpp
)
target_link_libraries(command_manager_test ${wxWidgets_LIBRARIES})
add_test(NAME command_manager_test COMMAND command_manager_test)

add_executable(fbcpp_service_test
    ${SOURCEDIR}/engine/db/fbcpp/FbCppServiceTest.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp

    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(fbcpp_service_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME fbcpp_service_test COMMAND fbcpp_service_test)

add_executable(dml_returning_test
    ${SOURCEDIR}/engine/db/fbcpp/DmlReturningTest.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp

    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(dml_returning_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME dml_returning_test COMMAND dml_returning_test)

add_executable(profiler_test
    ${SOURCEDIR}/engine/db/fbcpp/ProfilerTest.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp

    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(profiler_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME profiler_test COMMAND profiler_test)

add_executable(firebird_type_utils_test
    ${SOURCEDIR}/core/FirebirdTypeUtilsTest.cpp
    ${SOURCEDIR}/core/FirebirdTypeUtils.cpp
    ${SOURCEDIR}/core/FirebirdTypeUtilsStub.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
    ${SOURCEDIR}/core/FRError.cpp
)
target_link_libraries(firebird_type_utils_test ${wxWidgets_LIBRARIES})
add_test(NAME firebird_type_utils_test COMMAND firebird_type_utils_test)

add_executable(publication_test
    ${SOURCEDIR}/metadata/PublicationTest.cpp
    ${SOURCEDIR}/metadata/publication.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(publication_test ${wxWidgets_LIBRARIES})
add_test(NAME publication_test COMMAND publication_test)

add_executable(maintenance_config_test
    ${SOURCEDIR}/engine/db/MaintenanceConfigTest.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(maintenance_config_test ${wxWidgets_LIBRARIES})
add_test(NAME maintenance_config_test COMMAND maintenance_config_test)

add_executable(schema_visualization_test
    ${SOURCEDIR}/gui/SchemaVisualizationTest.cpp
    ${SOURCEDIR}/gui/SchemaHtmlGenerator.cpp
)
target_link_libraries(schema_visualization_test ${wxWidgets_LIBRARIES})
add_test(NAME schema_visualization_test COMMAND schema_visualization_test)

add_executable(schema_refactoring_test
    ${SOURCEDIR}/metadata/SchemaRefactoringHelperTest.cpp
    ${SOURCEDIR}/metadata/SchemaRefactoringHelper.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(schema_refactoring_test ${wxWidgets_LIBRARIES})
add_test(NAME schema_refactoring_test COMMAND schema_refactoring_test)

add_executable(json_expression_test
    ${SOURCEDIR}/core/JsonExpressionHelperTest.cpp
    ${SOURCEDIR}/core/JsonExpressionHelper.cpp
    ${SOURCEDIR}/sql/Identifier.cpp
    ${SQL_TEST_STUB_SOURCES}
)
if (TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(json_expression_test ${wxWidgets_LIBRARIES} nlohmann_json::nlohmann_json)
else()
    target_link_libraries(json_expression_test ${wxWidgets_LIBRARIES})
endif()
add_test(NAME json_expression_test COMMAND json_expression_test)

add_executable(data_transfer_test
    ${SOURCEDIR}/core/DataTransferHelperTest.cpp
    ${SOURCEDIR}/core/DataTransferHelper.cpp
    ${SOURCEDIR}/sql/Identifier.cpp
    ${SQL_TEST_STUB_SOURCES}
)
if (TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(data_transfer_test ${wxWidgets_LIBRARIES} nlohmann_json::nlohmann_json)
else()
    target_link_libraries(data_transfer_test ${wxWidgets_LIBRARIES})
endif()
add_test(NAME data_transfer_test COMMAND data_transfer_test)

add_executable(temporal_table_test
    ${SOURCEDIR}/metadata/TemporalTableHelperTest.cpp
    ${SOURCEDIR}/metadata/TemporalTableHelper.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(temporal_table_test ${wxWidgets_LIBRARIES})
add_test(NAME temporal_table_test COMMAND temporal_table_test)

add_executable(vector_helper_test
    ${SOURCEDIR}/core/VectorHelperTest.cpp
    ${SOURCEDIR}/core/VectorHelper.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(vector_helper_test ${wxWidgets_LIBRARIES})
add_test(NAME vector_helper_test COMMAND vector_helper_test)

add_executable(privilege_test
    ${SOURCEDIR}/metadata/PrivilegeTest.cpp
    ${SOURCEDIR}/metadata/privilege.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(privilege_test ${wxWidgets_LIBRARIES})
add_test(NAME privilege_test COMMAND privilege_test)

# Regression test for issue #766 (Embedded connection failing in Users::load()
# when UserManager plugins or SECURITY5.FDB are absent).
add_executable(users_embedded_load_test
    ${SOURCEDIR}/metadata/UsersEmbeddedLoadTest.cpp
    ${SOURCEDIR}/metadata/User.cpp
    ${SOURCEDIR}/metadata/MetadataItemVisitor.cpp
    ${SOURCEDIR}/sql/Identifier.cpp
    ${SOURCEDIR}/sql/SqlTokenizer.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/Visitor.cpp
    ${SOURCEDIR}/core/ProgressIndicator.cpp
    ${SOURCEDIR}/core/FRError.cpp
)
target_link_libraries(users_embedded_load_test ${wxWidgets_LIBRARIES})
add_test(NAME users_embedded_load_test COMMAND users_embedded_load_test)

add_executable(data_grid_date_test
    ${SOURCEDIR}/gui/controls/DataGridDateTest.cpp
    ${SOURCEDIR}/gui/controls/DataGridRowBuffer.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(data_grid_date_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME data_grid_date_test COMMAND data_grid_date_test)

add_executable(data_grid_fetch_test
    ${SOURCEDIR}/gui/controls/DataGridFetchTest.cpp
    ${SOURCEDIR}/gui/controls/DataGridRowBuffer.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(data_grid_fetch_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME data_grid_fetch_test COMMAND data_grid_fetch_test)

add_executable(benchmark_test
    ${SOURCEDIR}/engine/BenchmarkTest.cpp
    ${SOURCEDIR}/engine/Benchmark.cpp
    ${SOURCEDIR}/engine/BenchmarkAnalyzer.cpp
    ${SOURCEDIR}/engine/BenchmarkCompare.cpp
    ${SOURCEDIR}/engine/BenchmarkHtml.cpp
    ${SOURCEDIR}/engine/BenchmarkResults.cpp
    ${SOURCEDIR}/engine/BenchmarkSql.cpp
    ${SOURCEDIR}/engine/BenchmarkSystemInfo.cpp
    ${SOURCEDIR}/engine/BenchmarkSystemReport.cpp
    ${SOURCEDIR}/engine/BenchmarkValues.cpp
)
# the system information uses the Windows libraries of FlameRobin
target_link_libraries(benchmark_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
# registry.golden and the saved reports of every format (fixtures)
add_test(NAME benchmark_test COMMAND benchmark_test
    ${CMAKE_SOURCE_DIR}/src/engine/testdata/benchmark)

add_executable(benchmark_runner_test
    ${SOURCEDIR}/engine/BenchmarkRunnerTest.cpp
    ${SOURCEDIR}/engine/Benchmark.cpp
    ${SOURCEDIR}/engine/BenchmarkAnalyzer.cpp
    ${SOURCEDIR}/engine/BenchmarkCompare.cpp
    ${SOURCEDIR}/engine/BenchmarkHtml.cpp
    ${SOURCEDIR}/engine/BenchmarkRunner.cpp
    ${SOURCEDIR}/engine/BenchmarkSql.cpp
    ${SOURCEDIR}/engine/BenchmarkSystemInfo.cpp
    ${SOURCEDIR}/engine/BenchmarkSystemReport.cpp
    ${SOURCEDIR}/engine/BenchmarkValues.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(benchmark_runner_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME benchmark_runner_test COMMAND benchmark_runner_test)

add_executable(execute_routine_dialog_test
    ${SOURCEDIR}/gui/ExecuteRoutineDialogTest.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(execute_routine_dialog_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME execute_routine_dialog_test COMMAND execute_routine_dialog_test)

add_executable(completion_popup_test
    ${SOURCEDIR}/gui/controls/CompletionPopupTest.cpp
)
target_link_libraries(completion_popup_test ${wxWidgets_LIBRARIES})
add_test(NAME completion_popup_test COMMAND completion_popup_test)

# A closed frame isn't closed again before wx deletes it.
add_executable(base_frame_test
    ${SOURCEDIR}/gui/BaseFrameTest.cpp
    ${SOURCEDIR}/gui/BaseFrame.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/sql/TestStringUtils.cpp
)
target_link_libraries(base_frame_test ${wxWidgets_LIBRARIES})
add_test(NAME base_frame_test COMMAND base_frame_test)

# Marker of the environment in tabs (issue #864).
add_executable(environment_marker_test
    ${SOURCEDIR}/gui/EnvironmentMarkerTest.cpp
    ${SOURCEDIR}/gui/EnvironmentMarker.cpp
)
target_link_libraries(environment_marker_test ${wxWidgets_LIBRARIES})
add_test(NAME environment_marker_test COMMAND environment_marker_test)

# Event forwarding and host discovery for embedded tabs and dockable panes (#841).
add_executable(embedded_contents_test
    ${SOURCEDIR}/gui/EmbeddedContentsTest.cpp
)
target_link_libraries(embedded_contents_test ${wxWidgets_LIBRARIES})
add_test(NAME embedded_contents_test COMMAND embedded_contents_test)

# Preference for the number of rows in the completion list (issue #835, PR #842).
add_executable(completion_list_rows_test
    ${SOURCEDIR}/gui/controls/CompletionListRowsTest.cpp
    ${SOURCEDIR}/gui/controls/CompletionPopup.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/sql/TestStringUtils.cpp
)
target_compile_definitions(completion_list_rows_test PRIVATE FR_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(completion_list_rows_test ${wxWidgets_LIBRARIES})
add_test(NAME completion_list_rows_test COMMAND completion_list_rows_test)

add_executable(data_grid_null_sort_test
    ${SOURCEDIR}/gui/controls/DataGridNullSortTest.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(data_grid_null_sort_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME data_grid_null_sort_test COMMAND data_grid_null_sort_test)

add_executable(data_grid_sort_partial_fetch_test
    ${SOURCEDIR}/gui/controls/DataGridSortPartialFetchTest.cpp
    ${SQL_TEST_STUB_SOURCES}
)
target_link_libraries(data_grid_sort_partial_fetch_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME data_grid_sort_partial_fetch_test COMMAND data_grid_sort_partial_fetch_test)

add_executable(about_box_plugins_test
    ${SOURCEDIR}/gui/AboutBoxPluginsTest.cpp
    ${SOURCEDIR}/gui/AboutBoxPlugins.cpp
)
target_link_libraries(about_box_plugins_test ${wxWidgets_LIBRARIES} ${FR_LIBS} fb-cpp::fb-cpp)
add_test(NAME about_box_plugins_test COMMAND about_box_plugins_test)

add_executable(data_grid_octets_test
    ${SOURCEDIR}/gui/controls/DataGridOctetsTest.cpp
    ${SOURCEDIR}/gui/controls/DataGridRowBuffer.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(data_grid_octets_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME data_grid_octets_test COMMAND data_grid_octets_test)

add_executable(uri_processor_test
    ${SOURCEDIR}/core/URIProcessorTest.cpp
    ${SOURCEDIR}/core/URIProcessor.cpp
)
target_link_libraries(uri_processor_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME uri_processor_test COMMAND uri_processor_test)

add_executable(portable_settings_test
    ${SOURCEDIR}/config/PortableSettingsTest.cpp
    ${SOURCEDIR}/config/PortableSettings.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/sql/TestStringUtils.cpp
)
target_link_libraries(portable_settings_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME portable_settings_test COMMAND portable_settings_test)

add_executable(tree_activate_action_test
    ${SOURCEDIR}/gui/TreeActivateActionTest.cpp
)
target_compile_definitions(tree_activate_action_test PRIVATE FR_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(tree_activate_action_test ${wxWidgets_LIBRARIES})
add_test(NAME tree_activate_action_test COMMAND tree_activate_action_test)

add_executable(master_password_test
    ${SOURCEDIR}/metadata/MasterPasswordTest.cpp
    ${SOURCEDIR}/MasterPassword.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/sql/TestStringUtils.cpp
)
target_link_libraries(master_password_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME master_password_test COMMAND master_password_test)

add_executable(code_template_alias_test
    ${SOURCEDIR}/core/CodeTemplateAliasTest.cpp
    ${SOURCEDIR}/core/TemplateProcessor.cpp
    ${SOURCEDIR}/core/ProgressIndicator.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(code_template_alias_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME code_template_alias_test COMMAND code_template_alias_test)

add_executable(load_entire_file_test
    ${SOURCEDIR}/core/LoadEntireFileTest.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(load_entire_file_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME load_entire_file_test COMMAND load_entire_file_test)

add_executable(printable_html_window_test
    ${SOURCEDIR}/gui/controls/PrintableHtmlWindowTest.cpp
    ${SOURCEDIR}/gui/controls/PrintableHtmlWindow.cpp
    ${SOURCEDIR}/gui/FRStyleManager.cpp
    ${SOURCEDIR}/gui/FRStyle.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
    ${SOURCEDIR}/core/URIProcessor.cpp
)
target_link_libraries(printable_html_window_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME printable_html_window_test COMMAND printable_html_window_test)

add_executable(sql_execution_worker_test
    ${SOURCEDIR}/sql/SqlExecutionWorkerTest.cpp
)
add_test(NAME sql_execution_worker_test COMMAND sql_execution_worker_test)

# Regression test for issue #772 (Record count label next to filter field truncated until resize).
add_executable(filter_count_label_test
    ${SOURCEDIR}/gui/controls/FilterCountLabelTest.cpp
    ${SOURCEDIR}/gui/controls/ControlUtils.cpp
)
target_link_libraries(filter_count_label_test ${wxWidgets_LIBRARIES})
add_test(NAME filter_count_label_test COMMAND filter_count_label_test)

# Regression test for issue #773 (Debounced, cancellable background filtering for large result sets).
add_executable(data_grid_async_filter_test
    ${SOURCEDIR}/gui/controls/DataGridAsyncFilterTest.cpp
    ${SOURCEDIR}/gui/controls/DataGridFilterUtils.cpp
    ${SOURCEDIR}/gui/controls/DataGridRowBuffer.cpp
)
target_link_libraries(data_grid_async_filter_test ${wxWidgets_LIBRARIES})
add_test(NAME data_grid_async_filter_test COMMAND data_grid_async_filter_test)

# Regression test for issue #779 (EXECUTE BLOCK parameter preprocessing and BLOB/transaction lifetime safety).
add_executable(fbcpp_execute_block_test
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExecuteBlockTest.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(fbcpp_execute_block_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME fbcpp_execute_block_test COMMAND fbcpp_execute_block_test)

# Regression test for issue #888 (keep transaction active after normal COMMIT failure).
add_executable(failed_commit_test
    ${SOURCEDIR}/engine/db/fbcpp/FailedCommitTest.cpp
    ${SOURCEDIR}/engine/db/DatabaseFactory.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(failed_commit_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME failed_commit_test COMMAND failed_commit_test)

# A lost connection must be an error and not end the program (SIGPIPE, which
# Windows doesn't have).
if (NOT WIN32)
    add_executable(lost_connection_test
        ${SOURCEDIR}/engine/db/fbcpp/LostConnectionTest.cpp
        ${SOURCEDIR}/engine/db/DatabaseFactory.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
        ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
        ${SOURCEDIR}/core/FRInt128.cpp
        ${SOURCEDIR}/core/FRDecimal.cpp
        ${SOURCEDIR}/core/FRError.cpp
        ${SOURCEDIR}/core/StringUtils.cpp
    )
    target_link_libraries(lost_connection_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
    add_test(NAME lost_connection_test COMMAND lost_connection_test)
endif ()

# Unit and regression test for issue #780 (Current-statement Statistics tab,
# Statistics History tab, collapsible formatting, and history sync).
add_executable(stats_output_test
    ${SOURCEDIR}/gui/StatsOutputTest.cpp
    ${SOURCEDIR}/gui/StatsOutputModel.cpp
)
target_link_libraries(stats_output_test ${wxWidgets_LIBRARIES})
add_test(NAME stats_output_test COMMAND stats_output_test)

# Unit and regression test for Generator and Generators collection (PR #794).
add_executable(generator_test
    ${SOURCEDIR}/metadata/GeneratorTest.cpp
    ${SOURCEDIR}/metadata/generator.cpp
    ${SOURCEDIR}/metadata/MetadataItemVisitor.cpp
    ${SOURCEDIR}/sql/Identifier.cpp
    ${SOURCEDIR}/sql/SqlTokenizer.cpp
    ${SOURCEDIR}/sql/StatementBuilder.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/Visitor.cpp
    ${SOURCEDIR}/core/ProgressIndicator.cpp
    ${SOURCEDIR}/core/FRError.cpp
)
target_link_libraries(generator_test ${wxWidgets_LIBRARIES})
add_test(NAME generator_test COMMAND generator_test)

# Common metadata + DAL sources for tests exercising real Database / metadata items.
set(METADATA_DB_TEST_SOURCES
    ${SOURCEDIR}/metadata/CharacterSet.cpp
    ${SOURCEDIR}/metadata/Collation.cpp
    ${SOURCEDIR}/metadata/column.cpp
    ${SOURCEDIR}/metadata/constraints.cpp
    ${SOURCEDIR}/metadata/CreateDDLVisitor.cpp
    ${SOURCEDIR}/metadata/database.cpp
    ${SOURCEDIR}/metadata/domain.cpp
    ${SOURCEDIR}/metadata/exception.cpp
    ${SOURCEDIR}/metadata/function.cpp
    ${SOURCEDIR}/metadata/generator.cpp
    ${SOURCEDIR}/metadata/Index.cpp
    ${SOURCEDIR}/metadata/IndexDDL.cpp
    ${SOURCEDIR}/metadata/metadataitem.cpp
    ${SOURCEDIR}/metadata/MetadataItemCreateStatementVisitor.cpp
    ${SOURCEDIR}/metadata/MetadataItemDescriptionVisitor.cpp
    ${SOURCEDIR}/metadata/MetadataItemURIHandlerHelper.cpp
    ${SOURCEDIR}/metadata/MetadataItemVisitor.cpp
    ${SOURCEDIR}/metadata/MetadataTemplateCmdHandler.cpp
    ${SOURCEDIR}/metadata/MetadataTemplateManager.cpp
    ${SOURCEDIR}/metadata/package.cpp
    ${SOURCEDIR}/metadata/parameter.cpp
    ${SOURCEDIR}/metadata/privilege.cpp
    ${SOURCEDIR}/metadata/procedure.cpp
    ${SOURCEDIR}/metadata/publication.cpp
    ${SOURCEDIR}/metadata/relation.cpp
    ${SOURCEDIR}/metadata/role.cpp
    ${SOURCEDIR}/metadata/root.cpp
    ${SOURCEDIR}/metadata/RoutineHelper.cpp
    ${SOURCEDIR}/metadata/schema.cpp
    ${SOURCEDIR}/metadata/SchemaRefactoringHelper.cpp
    ${SOURCEDIR}/metadata/TemporalTableHelper.cpp
    ${SOURCEDIR}/metadata/server.cpp
    ${SOURCEDIR}/metadata/table.cpp
    ${SOURCEDIR}/metadata/trigger.cpp
    ${SOURCEDIR}/metadata/User.cpp
    ${SOURCEDIR}/metadata/view.cpp
    ${SOURCEDIR}/engine/MetadataLoader.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppDatabase.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppTransaction.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppStatement.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppService.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppBlob.cpp
    ${SOURCEDIR}/engine/db/fbcpp/FbCppExtensions.cpp
    ${SOURCEDIR}/core/CodeTemplateProcessor.cpp
    ${SOURCEDIR}/core/FRDecimal.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/FRInt128.cpp
    ${SOURCEDIR}/core/FirebirdTypeUtils.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/ProgressIndicator.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/TemplateProcessor.cpp
    ${SOURCEDIR}/core/URIProcessor.cpp
    ${SOURCEDIR}/core/Visitor.cpp
    ${SOURCEDIR}/sql/Identifier.cpp
    ${SOURCEDIR}/sql/IncompleteStatement.cpp
    ${SOURCEDIR}/sql/MultiStatement.cpp
    ${SOURCEDIR}/sql/SelectStatement.cpp
    ${SOURCEDIR}/sql/SqlStatement.cpp
    ${SOURCEDIR}/sql/SqlTokenizer.cpp
    ${SOURCEDIR}/sql/SqlFormatter.cpp
    ${SOURCEDIR}/sql/StatementBuilder.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/config/DatabaseConfig.cpp
    ${SOURCEDIR}/config/LocalSettings.cpp
    ${SOURCEDIR}/MasterPassword.cpp
    ${SOURCEDIR}/SecretStore.cpp
)

# Regression test for issue #799 (Automatic RDB$DB_KEY in Browse data when table lacks PK/UNIQUE).
add_executable(browse_data_dbkey_test
    ${SOURCEDIR}/metadata/BrowseDataDbKeyTest.cpp
    ${SOURCEDIR}/gui/controls/DataGridTable.cpp
    ${SOURCEDIR}/gui/controls/DataGrid.cpp
    ${SOURCEDIR}/gui/FRLayoutConfig.cpp
    ${SOURCEDIR}/gui/FRStyle.cpp
    ${SOURCEDIR}/gui/FRStyleManager.cpp
    ${SOURCEDIR}/gui/controls/DataGridRows.cpp
    ${SOURCEDIR}/gui/controls/DataGridRowBuffer.cpp
    ${SOURCEDIR}/gui/controls/DataGridFilterUtils.cpp
    ${METADATA_DB_TEST_SOURCES}
)
target_compile_definitions(browse_data_dbkey_test PRIVATE FR_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(browse_data_dbkey_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME browse_data_dbkey_test COMMAND browse_data_dbkey_test)

# Regression test for PR #812 (Database::getSecurityProtocolStatus() across Firebird versions).
add_executable(database_security_status_test
    ${SOURCEDIR}/metadata/DatabaseSecurityStatusTest.cpp
    ${METADATA_DB_TEST_SOURCES}
)
target_link_libraries(database_security_status_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME database_security_status_test COMMAND database_security_status_test)

# Regression test for PR #817 (Windows Firebird isql.exe path discovery and cmd.exe quoting).
add_executable(isql_launcher_test
    ${SOURCEDIR}/gui/IsqlLauncherTest.cpp
    ${SOURCEDIR}/gui/IsqlLauncher.cpp
)
target_link_libraries(isql_launcher_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME isql_launcher_test COMMAND isql_launcher_test)

# Regression test for PR #857 (ArtProvider SVG bundle default sizes for embedded and installed SVGs).
add_executable(art_provider_bundle_size_test
    ${SOURCEDIR}/core/ArtProviderBundleSizeTest.cpp
    ${SOURCEDIR}/core/ArtProvider.cpp
    ${SOURCEDIR}/gui/FRStyleManager.cpp
    ${SOURCEDIR}/gui/FRStyle.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(art_provider_bundle_size_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME art_provider_bundle_size_test COMMAND art_provider_bundle_size_test)

# Regression test for issue #862 (Database::reconnect preserves open frames/SQL editors and skips full metadata refresh).
add_executable(database_reconnect_test
    ${SOURCEDIR}/metadata/DatabaseReconnectTest.cpp
    ${METADATA_DB_TEST_SOURCES}
)
target_link_libraries(database_reconnect_test fb-cpp::fb-cpp ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME database_reconnect_test COMMAND database_reconnect_test)

# Regression test for PR #856 (database tree item text colour for enabled/disabled nodes).
add_executable(dbh_tree_item_colour_test
    ${SOURCEDIR}/gui/controls/DBHTreeItemColourTest.cpp
)
target_link_libraries(dbh_tree_item_colour_test ${wxWidgets_LIBRARIES})
add_test(NAME dbh_tree_item_colour_test COMMAND dbh_tree_item_colour_test)

# Regression test for Tier 3 #12 (indexed StatementHistory store, legacy migration, per-DB filter).
add_executable(statement_history_test
    ${SOURCEDIR}/StatementHistoryTest.cpp
    ${SOURCEDIR}/statementHistory.cpp
    ${SOURCEDIR}/config/Config.cpp
    ${SOURCEDIR}/core/Observer.cpp
    ${SOURCEDIR}/core/Subject.cpp
    ${SOURCEDIR}/core/FRError.cpp
    ${SOURCEDIR}/core/StringUtils.cpp
)
target_link_libraries(statement_history_test ${wxWidgets_LIBRARIES} ${FR_LIBS})
add_test(NAME statement_history_test COMMAND statement_history_test)

# Tests that use a Firebird server if IBPP_TEST_SERVER is set, run only these
# with "ctest -L firebird".
set_tests_properties(
    benchmark_runner_test
    browse_data_dbkey_test
    dal_types_test
    database_security_status_test
    dml_returning_test
    fbcpp_execute_block_test
    failed_commit_test
    fbcpp_service_test
    profiler_test
    PROPERTIES LABELS firebird
)
if (NOT WIN32)
    set_tests_properties(lost_connection_test PROPERTIES LABELS firebird)
endif ()

endif (BUILD_TESTING)


if (APPLE)
        set_target_properties(${PROJECT_NAME} PROPERTIES
                BUILD_WITH_INSTALL_RPATH FALSE
                BUILD_RPATH "${FR_RPATHS}"
                INSTALL_RPATH "${FR_RPATHS}"
                MACOSX_RPATH TRUE
        )
endif (APPLE)


#--------------------------------------
# Install
if (UNIX AND NOT APPLE)
	install(
		TARGETS flamerobin
		RUNTIME DESTINATION bin
	)
	install(
		DIRECTORY
			html-templates
			code-templates
			sys-templates
			conf-defs 
			xml-styles			
		DESTINATION share/flamerobin
	)
	install(
		DIRECTORY
			res/svg
			res/svg_classic
		DESTINATION share/flamerobin/images
	)
	install(
		FILES res/flamerobin.png
		DESTINATION share/pixmaps
	)
	install(
		DIRECTORY res/icons/hicolor/
		DESTINATION share/icons/hicolor
	)
	install(
		FILES res/svg/flamerobin.svg
		DESTINATION share/icons/hicolor/scalable/apps
	)
	install(
		FILES res/flamerobin.desktop
		DESTINATION share/applications
	)
	install(
		DIRECTORY
			docs
		DESTINATION share/flamerobin
		FILES_MATCHING
		PATTERN "*.html"
		PATTERN "*.css"
	)
	install(
		FILES docs/flamerobin.1
		DESTINATION share/man/man1
	)
endif (UNIX AND NOT APPLE)

if (APPLE)
	install(
		TARGETS flamerobin
		BUNDLE DESTINATION /Applications
		RUNTIME DESTINATION bin
	)
endif (APPLE)
