/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings

import android.view.ContextThemeWrapper
import android.widget.TextView
import androidx.core.view.allViews
import androidx.core.view.isVisible
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.RimeRuntimeSetting
import org.fcitx.fcitx5.android.core.RimeRuntimeSettingMode
import org.fcitx.fcitx5.android.core.RimeRuntimeSettingTarget
import org.fcitx.fcitx5.android.core.RimeRuntimeSettingValue
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

class SchemeSettingsListTest {
    private val setting = RimeRuntimeSetting(
        RimeRuntimeSettingTarget("one", "custom", "/data", 3),
        "Custom", RimeRuntimeSettingMode.Multiple, false,
        listOf(RimeRuntimeSettingValue("z", "Z", false), RimeRuntimeSettingValue("a", "A", true),
            RimeRuntimeSettingValue("b", "B", false))
    )
    private val items = listOf(
        MultiItem(true, "one", "One", listOf(setting)),
        MultiItem(false, "two", "Two", listOf(setting)),
        MultiItem(true, "plain", "Plain", runtimeSettingsLoaded = true),
    )

    @Test fun schemesStartCollapsedUntilExplicitlyExpanded() {
        assertEquals(emptySet<String>(), SchemeExpansionState(items).expanded)
    }

    @Test fun unloadedEnabledSchemeCanExpandButKnownEmptyAndFailedCannot() {
        val unloaded = MultiItem(true, "lazy", "Lazy")
        val disabled = MultiItem(false, "disabled", "Disabled")
        val failed = MultiItem(true, "failed", "Failed", failed = true)
        val empty = unloaded.copy(id = "empty", runtimeSettingsLoaded = true)
        val state = SchemeExpansionState(listOf(unloaded, disabled, failed, empty))
        listOf(unloaded, disabled, failed, empty).forEach { state.toggle(it.id) }
        assertEquals(setOf("lazy"), state.expanded)
        assertEquals(setOf("lazy"), SchemeExpansionState(
            listOf(unloaded, disabled, failed, empty), setOf("lazy", "failed", "empty")
        ).expanded)
    }

    @Test fun enablingAndDisablingFollowExpansionWithoutChangingOtherSchemes() {
        val state = SchemeExpansionState(items, setOf("one"))
        state.onEnabled("two", true)
        assertEquals(setOf("one", "two"), state.expanded)
        state.onEnabled("one", false)
        assertEquals(setOf("two"), state.expanded)
        state.onEnabled("plain", true)
        assertEquals(setOf("two"), state.expanded)
    }

    @Test fun manualCollapseAndRestoreDoNotDependOnEnabledState() {
        val state = SchemeExpansionState(items, setOf("one"))
        state.toggle("one")
        state.toggle("two")
        state.toggle("plain")
        assertEquals(setOf("two"), state.expanded)
        assertEquals(setOf("two"), SchemeExpansionState(items, state.expanded).expanded)
        assertEquals(emptySet<String>(), SchemeExpansionState(items, emptySet()).expanded)
    }

    @Test fun candidatePageSizeIsNativeAndShownAfterInputType() {
        val count = RimeRuntimeSetting(
            RimeRuntimeSettingTarget("one", "page_size", "/data", 3),
            "候选数量", RimeRuntimeSettingMode.Single, false,
            (1..10).map { RimeRuntimeSettingValue(it.toString(), "$it 个", it == 6) }
        )
        val input = setting.copy(target = setting.target.copy(group = "input_types"))
        val auxiliary = setting.copy(target = setting.target.copy(group = "aux_types"))
        val ordered = listOf(auxiliary, setting, count, input).inSchemeDisplayOrder()
        assertEquals(listOf("input_types", "page_size", "aux_types", "custom"), ordered.map { it.group })
        assertEquals(count, ordered[1])
        assertEquals(listOf("6"), ordered[1].selected)
        assertEquals((1..10).map(Int::toString), ordered[1].values.map { it.value })
        assertEquals(listOf("custom"), listOf(setting).inSchemeDisplayOrder().map { it.group })
    }

    @Test fun multipleSelectionPreservesDeclaredOrderAndAllowsEmptyList() {
        assertEquals(listOf("z", "a"), setting.selectedValues(booleanArrayOf(true, true, false)))
        assertEquals(listOf("a", "b"), setting.selectedValues(booleanArrayOf(false, true, true)))
        assertEquals(emptyList<String>(), setting.selectedValues(booleanArrayOf(false, false, false)))
    }
}

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class SchemeSettingsLoadingTest {
    @Test fun failedLoadCanRetryAndAnEmptySuccessIsFinal() {
        val context = ContextThemeWrapper(
            RuntimeEnvironment.getApplication(), R.style.Theme_FcitxSettings_Base_Light
        )
        val id = "scheme"
        val requests = mutableListOf<String>()
        val list = SchemeSettingsList(
            context, listOf(MultiItem(true, id, "Scheme", keyboardBindingAvailable = true)),
            minimum = 1, restoredSchemes = setOf(id),
            onSelectionChanged = {}, onMinimumReached = {}, onSettingChanged = { _, _ -> },
            onLoadSettings = { requests += it.id },
        )
        list.loadExpanded()
        list.finishLoading(id, null)

        val retry = list.root.allViews.filterIsInstance<TextView>().single {
            it.text == context.getString(R.string.rime_runtime_settings_retry)
        }
        assertTrue(retry.isVisible)
        assertFalse(list.entries.single().runtimeSettingsLoaded)
        assertTrue(retry.performClick())
        assertEquals(listOf(id, id), requests)
        assertFalse(retry.isVisible)

        list.finishLoading(id, emptyList())
        list.loadExpanded()
        assertTrue(list.entries.single().runtimeSettingsLoaded)
        assertEquals(listOf(id, id), requests)
        assertFalse(retry.isVisible)
    }
}
