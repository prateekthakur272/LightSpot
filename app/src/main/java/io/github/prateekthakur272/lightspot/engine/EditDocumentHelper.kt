package io.github.prateekthakur272.lightspot.engine

import org.json.JSONArray
import org.json.JSONObject
import java.util.UUID

/**
 * Pure Kotlin helper for mutating LightSpot's non-destructive edit document JSON:
 * `{ "version": 1, "operations": [ { "id": "...", "type": "...", "version": 1, "enabled": true, "parameters": {...} } ] }`
 */
object EditDocumentHelper {
    fun empty(): String = JSONObject().apply {
        put("schemaVersion", 1)
        put("operations", JSONArray())
    }.toString()

    data class OpNode(
        val id: String,
        val type: String,
        val version: Int,
        val enabled: Boolean,
        val parameters: JSONObject,
    )

    fun parseNodes(editJson: String): List<OpNode> {
        val root = runCatching { JSONObject(editJson) }.getOrNull() ?: return emptyList()
        val arr = root.optJSONArray("operations") ?: return emptyList()
        return List(arr.length()) { i ->
            val o = arr.getJSONObject(i)
            OpNode(
                id = o.optString("id", "op-$i"),
                type = o.optString("type", ""),
                version = o.optInt("version", 1),
                enabled = o.optBoolean("enabled", true),
                parameters = o.optJSONObject("parameters") ?: JSONObject(),
            )
        }
    }

    fun writeNodes(nodes: List<OpNode>): String {
        val arr = JSONArray()
        for (n in nodes) {
            arr.put(
                JSONObject().apply {
                    put("id", n.id)
                    put("type", n.type)
                    put("version", n.version)
                    put("enabled", n.enabled)
                    put("parameters", JSONObject(n.parameters.toString()))
                }
            )
        }
        return JSONObject().apply {
            put("schemaVersion", 1)
            put("operations", arr)
        }.toString()
    }

    fun upsertOperationParam(
        editJson: String,
        type: String,
        version: Int,
        paramName: String,
        value: Any,
        defaults: JSONObject = JSONObject(),
    ): Pair<String, String> {
        val nodes = parseNodes(editJson).toMutableList()
        val idx = nodes.indexOfLast { it.type == type }
        val opId: String
        if (idx >= 0) {
            val existing = nodes[idx]
            opId = existing.id
            val nextParams = JSONObject(existing.parameters.toString()).apply { put(paramName, value) }
            nodes[idx] = existing.copy(enabled = true, parameters = nextParams)
        } else {
            opId = "${type}-${UUID.randomUUID().toString().take(8)}"
            val nextParams = JSONObject(defaults.toString()).apply { put(paramName, value) }
            nodes.add(OpNode(id = opId, type = type, version = version, enabled = true, parameters = nextParams))
        }
        return writeNodes(nodes) to opId
    }

    fun resetOperation(editJson: String, type: String): String {
        val nodes = parseNodes(editJson).filterNot { it.type == type }
        return writeNodes(nodes)
    }

    fun toggleNode(editJson: String, id: String): String {
        val nodes = parseNodes(editJson).map {
            if (it.id == id) it.copy(enabled = !it.enabled) else it
        }
        return writeNodes(nodes)
    }

    fun removeNode(editJson: String, id: String): String {
        val nodes = parseNodes(editJson).filterNot { it.id == id }
        return writeNodes(nodes)
    }

    fun moveNode(editJson: String, fromIndex: Int, toIndex: Int): String {
        val nodes = parseNodes(editJson).toMutableList()
        if (fromIndex !in nodes.indices || toIndex !in nodes.indices || fromIndex == toIndex) return editJson
        val item = nodes.removeAt(fromIndex)
        nodes.add(toIndex, item)
        return writeNodes(nodes)
    }

    fun currentParam(editJson: String, type: String, paramName: String): Any? {
        val node = parseNodes(editJson).lastOrNull { it.type == type } ?: return null
        return if (node.parameters.has(paramName)) node.parameters.get(paramName) else null
    }
}
