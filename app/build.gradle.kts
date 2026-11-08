plugins {
  alias(libs.plugins.android.application)
  alias(libs.plugins.kotlin.compose)
}

android {
  namespace = "com.pitcharium"
  compileSdk {
    version = release(37) {
      minorApiLevel = 2
    }
  }
  ndkVersion = "30.0.16248370"

  defaultConfig {
    applicationId = "com.pitcharium"
    minSdk = 26
    targetSdk = 36
    versionCode = 2
    versionName = "0.2.0"

    ndk {
      abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64")
    }

    externalNativeBuild {
      cmake {
        // Oboe is distributed as a shared-STL prefab package.
        arguments += "-DANDROID_STL=c++_shared"
      }
    }
  }

  externalNativeBuild {
    cmake {
      path = file("src/main/cpp/CMakeLists.txt")
      version = "4.1.2"
    }
  }

  // Release signing comes from Gradle properties kept outside this repository, normally in
  // ~/.gradle/gradle.properties. Without them, assembleRelease produces an unsigned APK.
  val releaseStoreFile = providers.gradleProperty("pitcharium.signing.storeFile").orNull
  val releaseSigning = releaseStoreFile?.let { path ->
    signingConfigs.create("release") {
      storeFile = file(path)
      storeType = if (path.endsWith(".p12", ignoreCase = true)) "PKCS12" else "JKS"
      storePassword = providers.gradleProperty("pitcharium.signing.storePassword").get()
      keyAlias = providers.gradleProperty("pitcharium.signing.keyAlias").get()
      keyPassword = providers.gradleProperty("pitcharium.signing.keyPassword").get()
    }
  }

  buildTypes {
    release {
      isCrunchPngs = false
      isMinifyEnabled = true
      isShrinkResources = true
      proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"))
      releaseSigning?.let { signingConfig = it }
    }
    // Release-optimized build signed with the debug key, for on-device profiling.
    // Keeps the test-tone intent extra; not for distribution.
    create("profile") {
      initWith(getByName("release"))
      signingConfig = signingConfigs.getByName("debug")
      isProfileable = true
      matchingFallbacks += "release"
    }
  }

  compileOptions {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
  }

  buildFeatures {
    compose = true
    prefab = true
    buildConfig = true
  }
}

dependencies {
  implementation(platform(libs.androidx.compose.bom))
  implementation(libs.androidx.activity.compose)
  implementation(libs.androidx.compose.material.icons.core)
  implementation(libs.androidx.compose.material3)
  implementation(libs.androidx.compose.ui)
  implementation(libs.androidx.compose.ui.graphics)
  implementation(libs.androidx.core.ktx)
  implementation(libs.androidx.lifecycle.runtime.compose)
  implementation(libs.androidx.lifecycle.runtime.ktx)
  implementation(libs.androidx.lifecycle.viewmodel.compose)
  implementation(libs.androidx.profileinstaller)
  implementation(libs.kotlinx.coroutines.android)
  implementation(libs.kotlinx.coroutines.core)
  implementation(libs.oboe)
}
