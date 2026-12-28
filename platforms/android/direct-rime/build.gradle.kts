plugins {
    alias(libs.plugins.android.application)
}

android {
    namespace = "org.fcitx.directrime"
    compileSdk = 36
    ndkVersion = providers.gradleProperty("ndkVersion").getOrElse("28.0.13004108")
    defaultConfig {
        applicationId = "wanxiang.pinyin.ime.lab"
        minSdk = Versions.minSdk
        targetSdk = 36
        versionCode = 1
        versionName = "0.1-experimental"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk { abiFilters += providers.gradleProperty("buildABI").getOrElse("arm64-v8a").split(",") }
        externalNativeBuild.cmake {
            arguments("-DANDROID_STL=c++_shared")
        }
    }
    externalNativeBuild.cmake {
        path = file("src/main/cpp/CMakeLists.txt")
        version = providers.gradleProperty("cmakeVersion").getOrElse("3.31.6")
    }
    sourceSets.getByName("main").kotlin.srcDir("src/engine/java")

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildTypes { release { isMinifyEnabled = false } }
    sourceSets.getByName("main").assets.directories.add(layout.buildDirectory.dir("rime-assets").get().asFile.path)
}

// Diagnostic app: empty workspace until an explicit test profile is installed.
val prepareRimeAssets = tasks.register<Sync>("prepareRimeAssets") {
    dependsOn(rootProject.tasks.named("prepareRimeSdk"))
    into(layout.buildDirectory.dir("rime-assets/shared"))
    from(rootProject.file("native/empty-workspace")) { include("default.yaml") }
}
tasks.named("preBuild") { dependsOn(prepareRimeAssets) }
tasks.configureEach {
    if (name.startsWith("configureCMake") || name.startsWith("buildCMake")) {
        dependsOn(rootProject.tasks.named("prepareRimeSdk"))
    }
}

dependencies {
    implementation(libs.kotlinx.coroutines)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.test.runner)
    androidTestImplementation(libs.junit)
}
