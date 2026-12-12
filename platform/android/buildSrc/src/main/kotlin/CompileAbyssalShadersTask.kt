import org.gradle.api.DefaultTask
import org.gradle.api.GradleException
import org.gradle.api.file.ConfigurableFileCollection
import org.gradle.api.file.DirectoryProperty
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.tasks.InputFile
import org.gradle.api.tasks.InputFiles
import org.gradle.api.tasks.OutputDirectory
import org.gradle.api.tasks.PathSensitive
import org.gradle.api.tasks.PathSensitivity
import org.gradle.api.tasks.TaskAction
import org.gradle.process.ExecOperations
import javax.inject.Inject

/**
 * Compiles demo GLSL shaders to SPIR-V for packaging under assets/shaders.
 * outputDir is an assets root; this task writes SPIR-V files under shaders/.
 */
abstract class CompileAbyssalShadersTask @Inject constructor(
    private val execOperations: ExecOperations,
) : DefaultTask() {

    @get:InputFile
    @get:PathSensitive(PathSensitivity.ABSOLUTE)
    abstract val glslcExecutable: RegularFileProperty

    @get:InputFiles
    @get:PathSensitive(PathSensitivity.RELATIVE)
    abstract val shaderSources: ConfigurableFileCollection

    /** Assets root registered with AGP; SPIR-V files are written under shaders/. */
    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @TaskAction
    fun compile() {
        val glslc = glslcExecutable.get().asFile
        if (!glslc.isFile) {
            throw GradleException(
                "glslc not found at ${glslc.absolutePath}. " +
                    "Install NDK shader-tools or set android.ndkVersion / local.properties sdk.dir."
            )
        }

        val sources = shaderSources.files.sortedBy { it.name }
        if (sources.isEmpty()) {
            throw GradleException("No shader sources configured for $name")
        }
        sources.forEach { src ->
            if (!src.isFile) {
                throw GradleException(
                    "Shader source missing: ${src.absolutePath}. " +
                        "Set -Pabyssal.workspaceDir or -Pabyssal.shaderDir " +
                        "(expected triangle.vert and base.frag)."
                )
            }
        }

        val assetsRoot = outputDir.get().asFile
        val shadersOut = assetsRoot.resolve("shaders")
        if (shadersOut.exists()) {
            shadersOut.deleteRecursively()
        }
        if (!shadersOut.mkdirs()) {
            throw GradleException("Could not create shader output dir: ${shadersOut.absolutePath}")
        }

        sources.forEach { src ->
            val outFile = shadersOut.resolve("${src.name}.spv")
            logger.lifecycle("Compiling ${src.name} -> ${outFile.name}")
            execOperations.exec {
                commandLine(
                    glslc.absolutePath,
                    src.absolutePath,
                    "-o",
                    outFile.absolutePath,
                    "--target-env=vulkan1.0",
                )
            }
            if (!outFile.isFile) {
                throw GradleException("glslc did not produce ${outFile.absolutePath}")
            }
        }
    }
}
