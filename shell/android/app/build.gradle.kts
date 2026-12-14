plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

// Which core the app links: the real core (the default since the end of
// M3), or "stub", the sample-data test aid (shell/android/CMakeLists.txt).
val core = (project.findProperty("waypoint.core") as String?) ?: "core"

// The test build on GitHub's releases (android-shell.yml, "prerelease"):
// CI passes the release tag and a version code that grows with each build
// (the commit's time in minutes), so a newer APK installs over an older one.
val releaseTag = (project.findProperty("waypoint.release") as String?) ?: "dev"
val releaseCode = (project.findProperty("waypoint.versionCode") as String?)?.toInt() ?: 1

android {
    namespace = "app.waypoint"
    compileSdk = 35
    // The NDK the harness builds the core with (.github/workflows/harness.yml: r27c).
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "app.waypoint"
        minSdk = 26
        targetSdk = 35
        versionCode = releaseCode
        versionName = "0.1 ($releaseTag)"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                arguments += listOf("-DWPA_CORE=$core", "-DANDROID_STL=none")
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../CMakeLists.txt")
        }
    }

    sourceSets {
        getByName("main") {
            // Figtree and Fraunces, and their licences (spec/STACK.md: both
            // apps bundle the two fonts), from the Windows shell's copy.
            assets.srcDirs("../../windows/fonts")
        }
    }

    signingConfigs {
        // The key of the test builds. It is in the repository on purpose:
        // no Actions secrets can be set from the build threads, and every
        // test APK must carry the same key or Android refuses to install it
        // over the last one. A real release key (a secret) replaces it before
        // the app is shared beyond Davy's own phone; that change needs one
        // uninstall, which deletes the app's own folder (README.md "Test builds").
        create("test") {
            storeFile = file("test-signing.jks")
            storePassword = "waypoint-test"
            keyAlias = "waypoint-test"
            keyPassword = "waypoint-test"
        }
    }

    buildTypes {
        getByName("release") {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("test")
        }
    }

    buildFeatures {
        compose = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = "17"
        allWarningsAsErrors = true
    }

    testOptions {
        unitTests.isReturnDefaultValues = true
    }

    packaging {
        resources.excludes += "/META-INF/{AL2.0,LGPL2.1}"
    }
}

dependencies {
    val bom = platform("androidx.compose:compose-bom:2024.12.01")
    implementation(bom)
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.ui:ui")

    testImplementation("junit:junit:4.13.2")
    // org.json is Android's; the unit tests on the JVM need a real one (Updates.kt).
    testImplementation("org.json:json:20240303")

    androidTestImplementation(bom)
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.compose.ui:ui-test-junit4")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
