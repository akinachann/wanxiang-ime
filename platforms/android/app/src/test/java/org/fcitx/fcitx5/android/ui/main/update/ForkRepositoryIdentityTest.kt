package org.fcitx.fcitx5.android.ui.main.update

import org.fcitx.fcitx5.android.utils.Const
import org.junit.Assert.assertEquals
import org.junit.Test

class ForkRepositoryIdentityTest {
    @Test
    fun appReleaseChecksAndDownloadLinksUseFork() {
        assertEquals("https://github.com/akinachann/wanxiang-ime", Const.githubRepo)
        assertEquals("${Const.githubRepo}/releases", Const.releasesUrl)
    }
}
