// The "AVPK" array container (see avatarproto/pack.py), read and written in Kotlin.
// Part of the Android app's own writing of the shared code (core/src/pack.h is the C++ one).
// Nothing in this package uses Android classes, so it also runs on a computer's JVM (android-app/portcli).
package com.emrehan.avatarproto.core

import java.io.BufferedInputStream
import java.io.BufferedOutputStream
import java.io.DataInputStream
import java.io.EOFException
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.TreeMap

class CoreException(message: String) : Exception(message)

class PackArray(
    val type: Int,          // 0 float32, 1 int32, 2 uint8
    val shape: IntArray,
    val data: ByteArray,    // the values as they are in the file (little endian)
) {
    val count: Int get() = shape.fold(1) { a, b -> a * b }

    /** The values as floats (a copy). Only for an array of type 0. */
    fun floats(): FloatArray = FloatArray(count).also { ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN).asFloatBuffer().get(it) }
    /** The values as integers (a copy). Only for an array of type 1. */
    fun ints(): IntArray = IntArray(count).also { ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN).asIntBuffer().get(it) }
    fun bytes(): ByteArray = data

    companion object {
        fun floats(shape: IntArray, values: FloatArray): PackArray {
            val data = ByteArray(values.size * 4)
            ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN).asFloatBuffer().put(values)
            return PackArray(0, shape, data)
        }
        fun ints(shape: IntArray, values: IntArray): PackArray {
            val data = ByteArray(values.size * 4)
            ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN).asIntBuffer().put(values)
            return PackArray(1, shape, data)
        }
        fun bytes(shape: IntArray, values: ByteArray) = PackArray(2, shape, values)
    }
}

/** Arrays by name, kept in the order of the names, which is the order the C++ writer uses (std::map). */
typealias Pack = TreeMap<String, PackArray>

fun readPack(path: String): Pack {
    val file = try {
        DataInputStream(BufferedInputStream(FileInputStream(path), 1 shl 16))
    } catch (e: java.io.IOException) {
        throw CoreException("cannot open $path")
    }
    file.use { f ->
        fun need(n: Int): ByteArray {
            val out = ByteArray(n)
            try {
                f.readFully(out)
            } catch (e: EOFException) {
                throw CoreException("truncated file: $path")
            }
            return out
        }
        fun u32(b: ByteArray, at: Int = 0) =
            (b[at].toInt() and 255) or ((b[at + 1].toInt() and 255) shl 8) or ((b[at + 2].toInt() and 255) shl 16) or ((b[at + 3].toInt() and 255) shl 24)
        if (!need(4).contentEquals("AVPK".toByteArray(Charsets.US_ASCII))) throw CoreException("not a pack file: $path")
        val count = u32(need(4))
        val out = Pack()
        repeat(count) {
            val l = need(2)
            val name = String(need((l[0].toInt() and 255) or ((l[1].toInt() and 255) shl 8)), Charsets.UTF_8)
            val head = need(2)
            val type = head[0].toInt() and 255
            val ndim = head[1].toInt() and 255
            val dims = need(4 * ndim)
            val shape = IntArray(ndim) { u32(dims, 4 * it) }
            out[name] = PackArray(type, shape, need(shape.fold(1) { a, b -> a * b } * (if (type == 2) 1 else 4)))
        }
        return out
    }
}

fun writePack(path: String, pack: Map<String, PackArray>) {
    val file = try {
        BufferedOutputStream(FileOutputStream(File(path)), 1 shl 16)
    } catch (e: java.io.IOException) {
        throw CoreException("cannot write $path")
    }
    file.use { f ->
        fun le32(v: Int) = byteArrayOf(v.toByte(), (v shr 8).toByte(), (v shr 16).toByte(), (v shr 24).toByte())
        f.write("AVPK".toByteArray(Charsets.US_ASCII))
        f.write(le32(pack.size))
        for ((name, a) in TreeMap(pack)) {
            val utf8 = name.toByteArray(Charsets.UTF_8)
            f.write(byteArrayOf(utf8.size.toByte(), (utf8.size shr 8).toByte()))
            f.write(utf8)
            f.write(byteArrayOf(a.type.toByte(), a.shape.size.toByte()))
            for (s in a.shape) f.write(le32(s))
            f.write(a.data)
        }
    }
}
