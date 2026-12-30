package com.example.cylinderworks.engine

import android.content.Context
import android.system.Os
import android.util.Log
import org.json.JSONObject
import org.json.JSONTokener
import java.io.DataInputStream
import java.io.File
import java.util.concurrent.Executors

/** A single ordered writer across activity and platform-view recreation. Only the
 * core supplies installed state; Flutter owns just the two library strings. */
internal class WorkshopStore private constructor(private val app: Context) {
    companion object {
        private const val TAG = "WorkshopStore"
        // Allow a full legacy 512 KiB library plus the installed engine.
        private const val MAX_BYTES = 1024 * 1024
        private var instance: WorkshopStore? = null

        @Synchronized fun from(context: Context): WorkshopStore =
            instance ?: WorkshopStore(context.applicationContext).also { instance = it }
    }

    private val file = File(app.filesDir, "workshop.json")
    private val backup = File(app.filesDir, "workshop.json.bak")
    private val io = Executors.newSingleThreadExecutor()
    private var writable = true
    private var original: ByteArray? = null
    private var damaged = false
    private var document = JSONObject()
    private var dirty = false
    private var lastState = ""

    init {
        // Prefetch while the platform view is being constructed.
        io.execute {
            try {
                original = read(file)
                val primary = decode(original)
                damaged = original != null && primary == null
                document = primary ?: decode(read(backup)) ?: legacy()
            } catch (e: Exception) {
                // An unreadable, oversized or newer file isn't a blank workshop.
                writable = false
                Log.w(TAG, "Leaving unreadable workshop untouched", e)
            }
        }
    }

    private fun read(path: File): ByteArray? {
        if (!path.exists()) return null
        return path.inputStream().use { stream ->
            val size = stream.channel.size()
            require(size in 0..MAX_BYTES.toLong())
            ByteArray(size.toInt()).also { DataInputStream(stream).readFully(it) }
        }
    }

    private fun parse(text: String): JSONObject {
        val reader = JSONTokener(text)
        val value = reader.nextValue() as JSONObject
        require(reader.nextClean() == '\u0000')
        return value
    }

    private fun decode(bytes: ByteArray?): JSONObject? {
        if (bytes == null) return null
        val obj = runCatching { parse(bytes.decodeToString(throwOnInvalidSequence = true)) }
            .getOrNull() ?: return null
        val version = if (obj.has("schemaVersion")) obj.get("schemaVersion") else 1
        require(version == 1 || version == 2)
        if (obj.opt("library") !is String || obj.opt("reference") !is String) return null
        // A corrupt installed block can be recovered independently below.
        if (version == 1) obj.remove("installed")
        return obj
    }

    private fun legacy(): JSONObject {
        val data = app.getSharedPreferences("workshop", Context.MODE_PRIVATE).getString("data", null)
        if (data.isNullOrEmpty()) return JSONObject().put("library", "").put("reference", "")
        return requireNotNull(decode(data.toByteArray()))
    }

    // One startup barrier, after selecting 2T and before exposing the solver.
    // This call waits, so no background task ever outlives the native handle.
    fun restore(handle: Long): Boolean = io.submit<Boolean> {
        if (document.optInt("schemaVersion") != 2) return@submit false
        val installed = document.optJSONObject("installed")
        if (installed != null && NativeBridge.nativeRestoreWorkshopState(handle, installed.toString())) {
            return@submit true
        }
        damaged = true
        val previous = runCatching { decode(read(backup)) }.getOrNull()
        val state = previous?.optJSONObject("installed") ?: return@submit false
        if (!NativeBridge.nativeRestoreWorkshopState(handle, state.toString())) return@submit false
        // Keep the newest library even if only the installed block is bad.
        document.put("installed", state)
        true
    }.get()

    fun get(reply: (String) -> Unit) {
        io.execute { reply(document.toString()) }
    }

    fun checkpoint(state: String) {
        if (state.isEmpty()) return
        io.execute {
            if (!writable || (state == lastState && !dirty)) return@execute
            if (state != lastState) {
                val installed = runCatching { parse(state) }.getOrNull() ?: return@execute
                if (installed.length() == 0) return@execute
                dirty = dirty || damaged || original == null ||
                    document.optJSONObject("installed")?.toString() != installed.toString()
                document.put("schemaVersion", 2).put("installed", installed)
                lastState = state
            }
            if (dirty) commit()
        }
    }

    fun save(data: String?, reply: (Boolean) -> Unit) {
        io.execute {
            val updates = runCatching {
                require(data != null && data.length <= MAX_BYTES && data.toByteArray().size <= MAX_BYTES)
                parse(data)
            }.getOrNull()
            val keys = listOf("library", "reference").filter { updates?.has(it) == true }
            if (!writable || lastState.isEmpty() || updates == null || keys.isEmpty() ||
                keys.any { updates.opt(it) !is String }) {
                reply(false)
                return@execute
            }
            val previous = keys.associateWith { document.getString(it) }
            for (key in keys) document.put(key, updates.getString(key))
            val saved = commit()
            if (!saved) for ((key, value) in previous) document.put(key, value)
            reply(saved)
        }
    }

    private fun commit(): Boolean = try {
        val bytes = document.toString().toByteArray()
        require(bytes.size <= MAX_BYTES)
        if (!bytes.contentEquals(original)) {
            original?.let { write(if (damaged) File(app.filesDir, "workshop.json.corrupt") else backup, it) }
            write(file, bytes)
            original = bytes
        }
        damaged = false
        dirty = false
        true
    } catch (e: Exception) {
        Log.w(TAG, "Could not save workshop", e)
        false
    }

    private fun write(path: File, bytes: ByteArray) {
        val temp = File(path.path + ".tmp")
        temp.outputStream().use { stream ->
            stream.write(bytes)
            stream.fd.sync()
        }
        Os.rename(temp.path, path.path)
    }
}
