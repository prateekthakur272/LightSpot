package io.github.prateekthakur272.lightspot

import android.content.ComponentCallbacks2
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import io.github.prateekthakur272.lightspot.data.EditProject
import io.github.prateekthakur272.lightspot.data.ProjectStore
import io.github.prateekthakur272.lightspot.data.SettingsStore
import io.github.prateekthakur272.lightspot.engine.EditorController
import io.github.prateekthakur272.lightspot.ui.screens.EditorScreen
import io.github.prateekthakur272.lightspot.ui.screens.HomeScreen
import io.github.prateekthakur272.lightspot.ui.screens.LicensesScreen
import io.github.prateekthakur272.lightspot.ui.screens.SettingsScreen
import io.github.prateekthakur272.lightspot.ui.theme.LightSpotTheme

class MainActivity : ComponentActivity(), ComponentCallbacks2 {
    private lateinit var store: ProjectStore
    private lateinit var settingsStore: SettingsStore
    private lateinit var controller: EditorController

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()

        store = ProjectStore(applicationContext)
        settingsStore = SettingsStore(applicationContext)
        controller = EditorController(applicationContext, store, settingsStore)

        setContent {
            LightSpotTheme {
                val state by controller.state.collectAsState()
                val settings by settingsStore.settings.collectAsState()
                var projects by remember { mutableStateOf(store.listProjects()) }
                var showSettings by remember { mutableStateOf(false) }
                var showLicenses by remember { mutableStateOf(false) }
                var cacheBytes by remember { mutableLongStateOf(0L) }
                val inEditor = state.project != null

                fun refreshProjects() {
                    projects = store.listProjects()
                }

                val photoPicker = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.PickVisualMedia(),
                ) { uri ->
                    if (uri != null) {
                        controller.openFromUri(uri)
                    }
                }

                val filePicker = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument(),
                ) { uri ->
                    if (uri != null) {
                        controller.openFromUri(uri)
                    }
                }

                BackHandler(enabled = showLicenses && !inEditor) {
                    showLicenses = false
                }

                BackHandler(enabled = showSettings && !showLicenses && !inEditor) {
                    showSettings = false
                }

                BackHandler(enabled = inEditor) {
                    controller.closeSession()
                    refreshProjects()
                }

                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .safeDrawingPadding(),
                ) {
                    when {
                        inEditor -> EditorScreen(
                            state = state,
                            settings = settings,
                            onBack = {
                                controller.closeSession()
                                refreshProjects()
                            },
                            onUndo = { controller.undo() },
                            onRedo = { controller.redo() },
                            onToggleHistogram = { controller.toggleHistogram() },
                            onSelectTab = { controller.selectTab(it) },
                            onSelectOp = { controller.selectOp(it) },
                            onParamChange = { op, name, value, interactive ->
                                controller.updateParam(op, name, value, interactive = interactive)
                            },
                            onFinishInteractive = { controller.finishInteractiveEdit() },
                            onResetOp = { controller.resetOp(it) },
                            onToggleNode = { controller.toggleNode(it) },
                            onDeleteNode = { controller.removeNode(it) },
                            onMoveNode = { from, to -> controller.moveNode(from, to) },
                            onResetAll = { controller.resetAllEdits() },
                            onRestoreJson = { controller.restoreEditJson(it) },
                            onSelectLookBrand = { controller.selectLookBrand(it) },
                            onApplyLook = { controller.applyLook(it, 1f, interactive = false) },
                            onLookAmountChange = { amount, interactive ->
                                controller.updateLookAmount(amount, interactive = interactive)
                            },
                            onAutoEnhance = { controller.applyAutoEnhance(it) },
                            onAutoHorizon = { controller.applyAutoHorizon() },
                            onExport = { controller.exportPhoto(it) },
                            onClearExportStatus = { controller.clearExportStatus() },
                            onDismissMessage = { controller.clearMessage() },
                        )
                        showLicenses -> LicensesScreen(
                            onBack = { showLicenses = false },
                        )
                        showSettings -> SettingsScreen(
                            settings = settings,
                            cacheBytesUsed = cacheBytes,
                            onUpdate = { transform ->
                                settingsStore.update(transform)
                                controller.applySettings(settingsStore.settings.value)
                            },
                            onClearCache = {
                                controller.clearCache()
                                cacheBytes = controller.cacheBytesUsed
                            },
                            onOpenLicenses = { showLicenses = true },
                            onBack = { showSettings = false },
                        )
                        else -> HomeScreen(
                            projects = projects,
                            store = store,
                            isLoading = state.isLoading,
                            errorMessage = state.errorMessage,
                            onPickPhoto = {
                                photoPicker.launch(
                                    PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly),
                                )
                            },
                            onOpenRawOrFile = {
                                filePicker.launch(arrayOf("*/*"))
                            },
                            onOpenSettings = {
                                cacheBytes = controller.cacheBytesUsed
                                showSettings = true
                            },
                            onOpenProject = { project: EditProject ->
                                controller.openProject(project)
                            },
                            onDeleteProject = { project: EditProject ->
                                store.deleteProject(project.id)
                                refreshProjects()
                            },
                            onDismissError = { controller.clearMessage() },
                        )
                    }
                }
            }
        }
    }

    override fun onTrimMemory(level: Int) {
        super.onTrimMemory(level)
        if (::controller.isInitialized) {
            controller.trimMemory(level)
        }
    }

    override fun onDestroy() {
        if (::controller.isInitialized) {
            controller.close()
        }
        super.onDestroy()
    }
}
