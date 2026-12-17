plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "org.x64vm"
    compileSdk = 34
    // Preinstalled on GitHub runners and installable via SDK manager;
    // keeps CI from downloading a second 2.5 GB NDK.
    ndkVersion = "27.3.13750724"

    defaultConfig {
        applicationId = "org.x64vm"
        minSdk = 31              // Poco X3 Pro runs Android 13 (33)
        targetSdk = 34
        versionCode = 1
        versionName = "0.1.0-m1"

        ndk {
            // Poco X3 Pro only — no other ABI is targeted (device-specific build)
            abiFilters += listOf("arm64-v8a")
        }
        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=c++_shared")
            }
        }
    }

    externalNativeBuild {
        cmake {
            // JNI glue library (native/x64vm); QEMU itself is built by
            // scripts/build-android.sh and bundled via jniLibs (see README).
            path = file("../native/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }
    packaging {
        jniLibs {
            // REQUIRED: libqemu-*.so are exec'd (chmod +x in nativeLibraryDir),
            // so they must be extracted as real files, not loaded from the APK.
            useLegacyPackaging = true
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }
}

dependencies {
    // Intentionally minimal: M1 uses framework widgets only (no appcompat),
    // keeping the dependency surface tiny for a system-heavy app.
}
