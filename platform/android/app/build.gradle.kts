plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

// Workspace root (abyssal-engine/ + apps/ + libs/). Override with -Pabyssal.workspaceDir=...
val abyssalWorkspaceDirProperty = findProperty("abyssal.workspaceDir") as String?
val abyssalWorkspaceDir: java.io.File =
    abyssalWorkspaceDirProperty
        ?.let { rootProject.file(it) }
        ?: rootProject.projectDir.resolve("../../..").normalize()

android {
    namespace = "abyssal.graphics.mobile.vulkan_engine"
    compileSdk = 35
    ndkVersion = "27.0.12077973"

    defaultConfig {
        applicationId = "abyssal.graphics.mobile.vulkan_engine"
        minSdk = 33
        targetSdk = 34
        versionCode = 1
        versionName = "1.0"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        ndk {
            // 64-bit devices + the x86_64 emulator (Vulkan 1.1 hardware is 64-bit)
            abiFilters += listOf("arm64-v8a", "x86_64")
        }
        externalNativeBuild {
            cmake {
                // libgame-activity_static.a is C++: link libc++ statically
                arguments += "-DANDROID_STL=c++_static"
                // Workspace root (abyssal-engine/ + libs/); default ../../.. in CMakeLists.txt
                if (abyssalWorkspaceDirProperty != null) {
                    arguments += "-DABYSSAL_WORKSPACE_DIR=" + abyssalWorkspaceDir.absolutePath.replace('\\', '/')
                }
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }
    kotlinOptions {
        jvmTarget = "11"
    }
    buildFeatures {
        prefab = true
    }
    sourceSets {
        getByName("main") {
            java.srcDirs("../java")
            kotlin.srcDirs("../java")
        }
    }
    externalNativeBuild {
        cmake {
            path = file("../CMakeLists.txt")
            version = "3.22.1"
        }
    }
}

val abyssalShaderDir: java.io.File =
    (findProperty("abyssal.shaderDir") as String?)
        ?.let { rootProject.file(it) }
        ?: abyssalWorkspaceDir.resolve("apps/00_Abyssal_Engine_Demo/src/shaders")

val compileAbyssalShadersHostTag: String = run {
    val os = System.getProperty("os.name").lowercase()
    when {
        os.contains("windows") -> "windows-x86_64"
        os.contains("mac") || os.contains("darwin") -> "darwin-x86_64"
        else -> "linux-x86_64"
    }
}

val glslcName = if (compileAbyssalShadersHostTag.startsWith("windows")) "glslc.exe" else "glslc"
val glslcPath = android.ndkDirectory.resolve("shader-tools/$compileAbyssalShadersHostTag/$glslcName")

// Custom task type lives in buildSrc so AGP can reference a DirectoryProperty for generated assets.
val compileAbyssalShaders = tasks.register<CompileAbyssalShadersTask>("compileAbyssalShaders") {
    description = "Compile Abyssal demo GLSL shaders to SPIR-V for APK assets"
    group = "build"
    glslcExecutable.set(glslcPath)
    shaderSources.from(
        abyssalShaderDir.resolve("triangle.vert"),
        abyssalShaderDir.resolve("base.frag"),
    )
    // Assets root: task writes shaders/<name>.spv so APK path is assets/shaders/...
    outputDir.set(layout.buildDirectory.dir("generated/abyssal/shaders/common"))
}

androidComponents {
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(
            compileAbyssalShaders,
            CompileAbyssalShadersTask::outputDir,
        )
    }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.appcompat)
    implementation(libs.material)
    implementation(libs.androidx.games.activity)
    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.junit)
    androidTestImplementation(libs.androidx.espresso.core)
}
