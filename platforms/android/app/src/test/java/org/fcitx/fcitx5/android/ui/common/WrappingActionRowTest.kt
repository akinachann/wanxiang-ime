/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.common

import android.app.Application
import android.view.View
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "mdpi", application = Application::class)
class WrappingActionRowTest {
    @Test fun fourActionsShareOneRowAndWrapToTwoAlignedPairs() {
        val row = WrappingActionRow(RuntimeEnvironment.getApplication()).apply {
            startAligned = true
            equalWidth = true
            repeat(4) {
                addView(object : View(context) {
                    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
                        setMeasuredDimension(resolveSize(68, widthMeasureSpec), resolveSize(48, heightMeasureSpec))
                    }
                })
            }
        }
        val buttons = (0 until row.childCount).map { row.getChildAt(it) }

        measureAndLayout(row, width = 320)
        assertEquals(listOf(0, 82, 164, 246), buttons.map { it.left })
        assertEquals(listOf(0, 0, 0, 0), buttons.map { it.top })
        assertEquals(listOf(74, 74, 74, 74), buttons.map { it.width })

        measureAndLayout(row, width = 264)
        assertEquals(listOf(0, 136, 0, 136), buttons.map { it.left })
        assertEquals(listOf(0, 0, 56, 56), buttons.map { it.top })
        assertEquals(listOf(128, 128, 128, 128), buttons.map { it.width })
    }

    private fun measureAndLayout(row: View, width: Int) {
        row.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
        row.layout(0, 0, row.measuredWidth, row.measuredHeight)
    }
}
