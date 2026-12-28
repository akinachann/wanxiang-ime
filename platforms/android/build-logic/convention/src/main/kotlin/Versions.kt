/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2026 Fcitx5 for Android Contributors
 */

import org.gradle.api.JavaVersion

object Versions {

    val java = JavaVersion.VERSION_17
    const val compileSdk = 36
    const val minSdk = 30
    const val targetSdk = 36

    const val defaultCMake = "3.31.6"
    const val defaultNDK = "28.0.13004108"
    const val defaultBuildTools = "36.1.0"

    private val versionPattern = Regex("(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)")

    fun parseVersionName(source: String): String = source.trim().also {
        calculateBaseVersionCode(it)
    }

    // Keep the rolling versionCode mapping and per-ABI suffix stable across releases.
    fun calculateBaseVersionCode(versionName: String): Int {
        require(versionPattern.matches(versionName)) { "Invalid version.txt: $versionName" }
        val (major, minor, patch) = versionName.split('.').map(String::toInt)
        require(major in 0..209 && minor in 0..999 && patch in 0..999) {
            "Version exceeds Android versionCode bounds: $versionName"
        }
        return (major * 1_000_000 + minor * 1_000 + patch).also {
            require(it in 1..209_999_999) { "Invalid Android base versionCode: $it" }
        }
    }

    val supportedABIs = setOf("armeabi-v7a", "arm64-v8a", "x86", "x86_64")
    const val fallbackABI = "arm64-v8a"

    fun calculateVersionCode(versionName: String, abi: String = fallbackABI): Int {
        val abiId = when (abi) {
            "armeabi-v7a" -> 1
            "arm64-v8a" -> 2
            "x86" -> 3
            "x86_64" -> 4
            else -> 0
        }
        return calculateBaseVersionCode(versionName) * 10 + abiId
    }
}
