package com.zyperos.installer

import android.content.ContextWrapper
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File

/** Where the image handed to the writer is kept */
class PreparerTest {
    @get:Rule
    val phone = TemporaryFolder()

    private inner class App : ContextWrapper(null) {
        override fun getCacheDir() = File(phone.root, "cache")
        override fun getNoBackupFilesDir() = File(phone.root, "no_backup")
        override fun getFilesDir() = File(phone.root, "files")
    }

    /**
     * Android empties an app's cache when the phone runs low on room, whatever the app is doing.
     * The writer opens the image a second time to read the card back, so it has to be there then
     */
    @Test
    fun theImageOutlivesTheCache() {
        val app = App()
        val head = File(Preparer.workDir(app), "head-1.img")
        val image = File(Preparer.imagesDir(app), "zyperos.img.xz")
        for (f in listOf(head, image)) {
            f.parentFile!!.mkdirs()
            f.writeText("image")
        }
        app.cacheDir.deleteRecursively()
        assertTrue(head.isFile)
        assertTrue(image.isFile)
    }
}
