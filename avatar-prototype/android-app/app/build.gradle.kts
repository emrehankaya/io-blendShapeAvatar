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
        versionName = "0.1"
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
    androidResources { noCompress += listOf("pack", "f32", "u32", "u8", "ktx", "filamat", "task", "tflite", "onnx") }
}

dependencies {
    implementation("com.google.mediapipe:tasks-vision:1.2.3")     // face landmarks and the skin mask; the model files are in assets
    implementation("com.microsoft.onnxruntime:onnxruntime-android:1.32.0")     // runs the surface-normal model
}
