package org.fcitx.fcitx5.android.ui.main.update

import android.app.Application
import androidx.work.ListenableWorker
import androidx.work.testing.TestListenableWorkerBuilder
import androidx.work.workDataOf
import org.fcitx.fcitx5.android.R
import kotlinx.coroutines.runBlocking
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = Application::class)
class DownloadStartupPolicyTest {
    @Test fun workerRejectsMissingReleaseAsset() = runBlocking {
        val worker = TestListenableWorkerBuilder.from(RuntimeEnvironment.getApplication(), HostsDownloadWorker::class.java).build()
        val message = RuntimeEnvironment.getApplication().getString(R.string.update_asset_failed)
        assertEquals(ListenableWorker.Result.failure(workDataOf(HostsDownloadWorker.ERROR to message)), worker.doWork())
    }
    @Test fun theMergedManifestDoesNotInitializeWorkManagerOnImeStartup() {
        val document = DocumentBuilderFactory.newInstance().apply { isNamespaceAware = true }.newDocumentBuilder()
            .parse(File("build/intermediates/merged_manifest/debug/processDebugMainManifest/AndroidManifest.xml"))
        val metadata = document.getElementsByTagName("meta-data")
        for (i in 0 until metadata.length) {
            assertNotEquals("androidx.work.WorkManagerInitializer", metadata.item(i).attributes
                .getNamedItemNS("http://schemas.android.com/apk/res/android", "name")?.nodeValue)
        }
    }
}
