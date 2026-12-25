plugins {
    id("com.android.application")
}

android {
    namespace = "com.emrehan.avatarproto"
    compileSdk = 36
    ndkVersion = "29.0.13599879"

    defaultConfig {
        applicationId = "com.emrehan.avatarproto"
        minSdk = 28
        targetSdk = 36
        versionCode = 1
        versionName = "1.0"
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild {
            cmake { arguments += "-DANDROID_STL=c++_static" }
        }
    }
    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }
    // Read from where the iPhone app takes them too: the body, the 3D places, and the avatars that come with the app (tools/ready_avatars.py;
    // people's faces, not in the repository). All lie side by side in the package; MainActivity.unpackAssets says when each is copied out.
    sourceSets["main"].assets.srcDirs("src/main/assets", "../../assets/core/body", "../../assets/core/places", "../../ios-capture/ReadyAvatars")
    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")     // a prototype: installable without a release key
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    // The packs and models are large and read through file paths from C++; do not compress them.
    androidResources { noCompress += listOf("pack", "f32", "u32", "u8", "ktx", "ktx2", "bin", "filamat", "task", "tflite", "onnx") }
}

// The speed test's sample is a person's measured face: not in what is handed on.
androidComponents {
    onVariants(selector().withBuildType("release")) { it.androidResources.ignoreAssetsPatterns.add("bench_fixture.pack") }
}

dependencies {
    implementation("com.google.mediapipe:tasks-vision:1.2.3")     // face landmarks and the skin mask; the model files are in assets
    implementation("com.microsoft.onnxruntime:onnxruntime-android:1.32.0")     // runs the surface-normal model
}
