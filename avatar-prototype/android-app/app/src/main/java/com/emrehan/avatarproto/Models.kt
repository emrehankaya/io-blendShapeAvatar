package com.emrehan.avatarproto

import android.content.Context
import com.google.mediapipe.tasks.core.BaseOptions
import java.io.FileInputStream
import java.nio.MappedByteBuffer
import java.nio.channels.FileChannel

/**
 * The MediaPipe models in the app's assets, each mapped into memory once and shared by all who use it. Given a model by its
 * name instead (setModelAssetPath), MediaPipe writes a copy of it to a file anew every time; done while another landmarker
 * is reading that file, the app was ended by the system (SIGBUS) or the model was called damaged (Galaxy A56, 21 December 2026).
 */
object Models {
    const val FACE = "face_landmarker.task"
    const val SEGMENTER = "selfie_multiclass.tflite"
    private val mapped = HashMap<String, MappedByteBuffer>()

    fun options(context: Context, name: String): BaseOptions.Builder = BaseOptions.builder().setModelAssetBuffer(synchronized(mapped) {
        mapped.getOrPut(name) { context.assets.openFd(name).use { fd -> FileInputStream(fd.fileDescriptor).channel.map(FileChannel.MapMode.READ_ONLY, fd.startOffset, fd.declaredLength) } }
    })
}
