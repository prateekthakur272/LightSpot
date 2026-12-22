package io.github.prateekthakur272.lightspot.data

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.util.UUID

data class EditProject(
    val id: String,
    val displayName: String,
    val sourceUri: String,
    val sourcePath: String?,
    val isRaw: Boolean,
    val width: Int,
    val height: Int,
    val editJson: String,
    val updatedAtMs: Long,
    val thumbnailPath: String?,
) {
    fun toJson(): JSONObject = JSONObject().apply {
        put("id", id)
        put("displayName", displayName)
        put("sourceUri", sourceUri)
        if (sourcePath != null) put("sourcePath", sourcePath)
        put("isRaw", isRaw)
        put("width", width)
        put("height", height)
        put("editJson", editJson)
        put("updatedAtMs", updatedAtMs)
        if (thumbnailPath != null) put("thumbnailPath", thumbnailPath)
    }

    companion object {
        fun fromJson(o: JSONObject): EditProject = EditProject(
            id = o.getString("id"),
            displayName = o.optString("displayName", "Untitled"),
            sourceUri = o.optString("sourceUri", ""),
            sourcePath = if (o.has("sourcePath") && !o.isNull("sourcePath")) o.getString("sourcePath") else null,
            isRaw = o.optBoolean("isRaw", false),
            width = o.optInt("width", 0),
            height = o.optInt("height", 0),
            editJson = o.optString("editJson", emptyEditDocumentJson()).let { raw ->
                runCatching {
                    val doc = JSONObject(raw)
                    if (!doc.has("schemaVersion")) {
                        doc.put("schemaVersion", 1)
                        doc.remove("version")
                        doc.toString()
                    } else raw
                }.getOrDefault(emptyEditDocumentJson())
            },
            updatedAtMs = o.optLong("updatedAtMs", 0L),
            thumbnailPath = if (o.has("thumbnailPath") && !o.isNull("thumbnailPath")) o.getString("thumbnailPath") else null,
        )

        fun emptyEditDocumentJson(): String = JSONObject().apply {
            put("schemaVersion", 1)
            put("operations", JSONArray())
        }.toString()
    }
}

/**
 * Fully offline, file-backed store for non-destructive edit projects.
 * Each project keeps its metadata + edit JSON + cached thumbnail under `filesDir/projects/<id>/`.
 */
class ProjectStore(private val context: Context) {
    private val rootDir: File = File(context.filesDir, "projects").apply { mkdirs() }

    fun listProjects(): List<EditProject> {
        val dirs = rootDir.listFiles { f -> f.isDirectory } ?: return emptyList()
        return dirs.mapNotNull { dir ->
            val meta = File(dir, "project.json")
            if (!meta.exists()) return@mapNotNull null
            runCatching { EditProject.fromJson(JSONObject(meta.readText())) }.getOrNull()
        }.sortedByDescending { it.updatedAtMs }
    }

    fun getProject(id: String): EditProject? {
        val meta = File(projectDir(id), "project.json")
        if (!meta.exists()) return null
        return runCatching { EditProject.fromJson(JSONObject(meta.readText())) }.getOrNull()
    }

    fun createProjectId(): String = UUID.randomUUID().toString()

    fun projectDir(id: String): File = File(rootDir, id).apply { mkdirs() }

    fun saveProject(project: EditProject) {
        val dir = projectDir(project.id)
        val target = File(dir, "project.json")
        val tmp = File(dir, "project.json.tmp")
        tmp.writeText(project.toJson().toString())
        if (!tmp.renameTo(target)) {
            target.writeText(project.toJson().toString())
            tmp.delete()
        }
    }

    fun saveThumbnail(projectId: String, bitmap: Bitmap): String {
        val dir = projectDir(projectId)
        val target = File(dir, "thumb.jpg")
        val tmp = File(dir, "thumb.jpg.tmp")
        val maxSide = 480
        val scale = minOf(1f, maxSide.toFloat() / maxOf(bitmap.width, bitmap.height).coerceAtLeast(1))
        val out = if (scale < 1f) {
            Bitmap.createScaledBitmap(
                bitmap,
                (bitmap.width * scale).toInt().coerceAtLeast(1),
                (bitmap.height * scale).toInt().coerceAtLeast(1),
                true,
            )
        } else {
            bitmap
        }
        FileOutputStream(tmp).use { fos ->
            out.compress(Bitmap.CompressFormat.JPEG, 82, fos)
        }
        if (out !== bitmap) out.recycle()
        if (!tmp.renameTo(target)) {
            tmp.copyTo(target, overwrite = true)
            tmp.delete()
        }
        return target.absolutePath
    }

    fun loadThumbnail(path: String?): Bitmap? {
        if (path.isNullOrEmpty()) return null
        val f = File(path)
        if (!f.exists()) return null
        return runCatching { BitmapFactory.decodeFile(f.absolutePath) }.getOrNull()
    }

    fun deleteProject(id: String) {
        val dir = File(rootDir, id)
        if (dir.exists()) dir.deleteRecursively()
    }

    fun copySourceIntoProject(projectId: String, displayName: String, bytes: ByteArray): File {
        val safeName = displayName.replace(Regex("[^A-Za-z0-9._-]"), "_").ifBlank { "source.bin" }
        val target = File(projectDir(projectId), "source_$safeName")
        target.writeBytes(bytes)
        return target
    }
}
