package com.emrehan.avatarproto

import android.content.Context
import android.media.MediaCodec
import android.media.MediaExtractor
import android.media.MediaFormat
import android.net.Uri
import android.provider.OpenableColumns
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * A sound file picked by the person, brought into the app's own folder as a WAV, which is what the shared speech code
 * reads: a WAV is copied as it is, anything else the phone can play (m4a, mp3, ogg ...) is decoded to 16-bit mono.
 */
object SoundFile {
    /** The name a picked file goes by, without its extension. */
    fun name(context: Context, uri: Uri): String {
        val shown = runCatching {
            context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { if (it.moveToFirst()) it.getString(0) else null }
        }.getOrNull() ?: uri.lastPathSegment ?: "ses"
        return shown.substringBeforeLast('.').map { if (it.isLetterOrDigit() || it in "-_ ") it else '_' }.joinToString("").trim().ifEmpty { "ses" }
    }

    /** Off the main thread. Throws when the file cannot be read. */
    fun bring(context: Context, uri: Uri, folder: File): File {
        folder.mkdirs()
        val out = File(folder, name(context, uri) + ".wav")
        val head = ByteArray(12)
        context.contentResolver.openInputStream(uri)?.use { input ->
            var got = 0
            while (got < 12) { val n = input.read(head, got, 12 - got); if (n < 0) break; got += n }
        } ?: throw IllegalStateException("dosya açılamadı")
        if (String(head, 0, 4, Charsets.US_ASCII) == "RIFF" && String(head, 8, 4, Charsets.US_ASCII) == "WAVE") {
            context.contentResolver.openInputStream(uri)!!.use { input -> out.outputStream().use { input.copyTo(it) } }
        } else {
            decode(context, uri, out)
        }
        return out
    }

    private fun decode(context: Context, uri: Uri, out: File) {
        val extractor = MediaExtractor()
        var decoder: MediaCodec? = null
        try {
            extractor.setDataSource(context, uri, null)
            val track = (0 until extractor.trackCount).firstOrNull { extractor.getTrackFormat(it).getString(MediaFormat.KEY_MIME)?.startsWith("audio/") == true }
                ?: throw IllegalStateException("dosyada ses yok")
            extractor.selectTrack(track)
            val format = extractor.getTrackFormat(track)
            val codec = MediaCodec.createDecoderByType(format.getString(MediaFormat.KEY_MIME)!!)
            decoder = codec
            codec.configure(format, null, null, 0)
            codec.start()
            var rate = format.getInteger(MediaFormat.KEY_SAMPLE_RATE)
            var channels = format.getInteger(MediaFormat.KEY_CHANNEL_COUNT)
            val sound = ByteArrayOutputStream()
            val info = MediaCodec.BufferInfo()
            var sentEnd = false
            var idle = 0
            while (true) {
                if (!sentEnd) {
                    val index = codec.dequeueInputBuffer(10_000)
                    if (index >= 0) {
                        val size = extractor.readSampleData(codec.getInputBuffer(index)!!, 0)
                        sentEnd = size < 0
                        codec.queueInputBuffer(index, 0, maxOf(size, 0), maxOf(extractor.sampleTime, 0), if (sentEnd) MediaCodec.BUFFER_FLAG_END_OF_STREAM else 0)
                        if (!sentEnd) extractor.advance()
                    }
                }
                val index = codec.dequeueOutputBuffer(info, 10_000)
                if (index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    rate = codec.outputFormat.getInteger(MediaFormat.KEY_SAMPLE_RATE)
                    channels = maxOf(codec.outputFormat.getInteger(MediaFormat.KEY_CHANNEL_COUNT), 1)
                } else if (index >= 0) {
                    idle = 0
                    val shorts = codec.getOutputBuffer(index)!!.apply { position(info.offset); limit(info.offset + info.size) }.order(ByteOrder.nativeOrder()).asShortBuffer()
                    while (shorts.remaining() >= channels) {
                        var sum = 0
                        repeat(channels) { sum += shorts.get() }
                        val mono = sum / channels
                        sound.write(mono and 0xff)
                        sound.write((mono shr 8) and 0xff)
                    }
                    val last = info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0
                    codec.releaseOutputBuffer(index, false)
                    if (last) break
                } else if (++idle > 500) {
                    throw IllegalStateException("ses çözülemedi")
                }
                if (sound.size() > 200_000_000) throw IllegalStateException("ses çok uzun")
            }
            val bytes = sound.toByteArray()
            if (bytes.isEmpty()) throw IllegalStateException("dosyada ses yok")
            val header = ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN)
            header.put("RIFF".toByteArray()).putInt(36 + bytes.size).put("WAVEfmt ".toByteArray()).putInt(16).putShort(1).putShort(1)
                .putInt(rate).putInt(rate * 2).putShort(2).putShort(16).put("data".toByteArray()).putInt(bytes.size)
            out.outputStream().use { it.write(header.array()); it.write(bytes) }
        } finally {
            runCatching { decoder?.stop() }
            decoder?.release()
            extractor.release()
        }
    }
}
