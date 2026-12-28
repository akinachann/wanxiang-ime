/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android

import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import androidx.appcompat.view.menu.MenuBuilder
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.fcitx.fcitx5.android.ui.main.settings.icon.IconThemeEditorActivity
import org.fcitx.fcitx5.android.ui.main.settings.theme.CustomThemeActivity
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.util.ReflectionHelpers
import java.io.ByteArrayOutputStream
import java.nio.charset.Charset
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class MinimumAndroidSdkTest {
    @Test fun zipNamesSupportUtf8AndGbkAtTheMinimumSdk() {
        for (charset in listOf(Charsets.UTF_8, Charset.forName("GBK"))) {
            val bytes = ByteArrayOutputStream().also { output ->
                ZipOutputStream(output, charset).use { zip ->
                    zip.putNextEntry(ZipEntry("我的主题.json"))
                    zip.write("{}".toByteArray())
                    zip.closeEntry()
                }
            }.toByteArray()
            ZipInputStream(bytes.inputStream(), charset).use {
                assertEquals("我的主题.json", it.nextEntry.name)
                assertEquals("{}", it.readBytes().decodeToString())
            }
        }
    }

    @Test fun iconMenuTintingWorksAtTheMinimumSdk() {
        val activity = Robolectric.buildActivity(IconThemeEditorActivity::class.java).get()
        activity.setTheme(R.style.Theme_FcitxSettings_Base_Light)
        ReflectionHelpers.setField(activity, "isEditingExisting", true)
        val menu = MenuBuilder(activity)
        assertTrue(activity.onCreateOptionsMenu(menu))
        assertEquals(3, menu.size())
        assertNotNull(menu.getItem(0).icon)
    }
    @Test fun colorPreviewReadsTheDrawableAtTheMinimumSdk() {
        val activity = Robolectric.buildActivity(CustomThemeActivity::class.java).get()
        val drawable = GradientDrawable().apply { setColor(Color.RED) }
        val method = CustomThemeActivity::class.java.getDeclaredMethod("previewColorOrNull", GradientDrawable::class.java)
        method.isAccessible = true
        assertEquals(Color.RED, method.invoke(activity, drawable))
    }
}
