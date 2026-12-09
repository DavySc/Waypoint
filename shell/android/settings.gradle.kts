// The Android app (docs/PLAN.md M9).  Build from this directory:
//   ./gradlew assembleDebug testDebugUnitTest
//   ./gradlew connectedDebugAndroidTest     (a device or emulator)
pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}
rootProject.name = "waypoint-android"
include(":app")
