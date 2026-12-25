package com.emrehan.avatarproto

import android.app.AlertDialog
import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.Color
import android.graphics.Outline
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.ViewOutlineProvider
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.PopupMenu
import android.widget.ProgressBar
import android.widget.ScrollView
import com.emrehan.avatarproto.studio.FaceInputs
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.ShapeMask
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import kotlin.concurrent.thread

/** Where the screens can send the person next (MainActivity does the going). */
interface Navigator {
    fun home()
    fun newAvatar()
    fun process(session: File)
    fun speak(avatar: File)
    fun tools()
}

/**
 * The first screen (the iPhone app's HomeScreen.swift): the chosen avatar, alive, with the two
 * things one does with it (make it speak, make a new one), every avatar made on this phone
 * in a row underneath (a touch brings one to the top), and captures whose avatar was never made.
 */
class HomeScreen(
    context: Context,
    private val library: AvatarLibrary,
    private val res: String,
    private val shapeNames: Array<String>,
    private val go: Navigator,
) : ScrollView(context) {
    private var avatarView: AvatarView? = null
    private var preparing = false
    private var arriving: Pair<Int, Int>? = null         // the avatars that come with the app are being laid out: so many of so many
    private val arrivingWords = Ui.label(context, "", 15f, Ui.secondary(context))
    private val gutter = Ui.dp(context, 20)
    private val inputs = FaceInputs()                   // the avatar waits, looking about (the shared controller's idle life)

    init {
        setBackgroundColor(Ui.background(context))
        isFillViewport = true
        // The avatars that come with the app are laid out first, once; then the list is what it is.
        val waiting = library.readyWaiting().size
        if (waiting > 0) {
            arriving = 0 to waiting
            rebuild()
            thread {
                library.bringReady { done, all -> post { arrivingWords.text = arrivingText(done, all) } }
                post {
                    arriving = null
                    library.reload()
                    settle()
                }
            }
        } else settle()
    }

    private fun arrivingText(done: Int, all: Int) = "Hazır avatarlar yerleştiriliyor… ${minOf(done + 1, all)}/$all"

    /** The list as it is, and the small pictures that are missing. */
    private fun settle() {
        if (left) return
        rebuild()
        // Avatars made before the row of avatars existed get their small pictures first; the live
        // avatar waits meanwhile (one drawing engine at a time).
        val missing = library.missingThumbnails()
        if (missing.isNotEmpty()) {
            preparing = true
            rebuild()
            thread {
                for (avatar in missing) AvatarLibrary.writeThumbnail(avatar, res)
                post {
                    preparing = false
                    library.reload()
                    rebuild()
                }
            }
        }
    }

    private var left = false

    /** Stops drawing and frees the engine; call when the screen is left. */
    fun close() {
        left = true
        stopDrawing()
    }

    private fun stopDrawing() {
        avatarView?.shutdown()
        avatarView = null
    }

    private fun rebuild() {
        if (left) return
        stopDrawing()
        removeAllViews()
        arriving?.let { return addView(arrivingState(it)) }
        val current = library.current
        addView(if (current?.avatar != null) content(current, current.avatar) else emptyState())
    }

    private fun column() = LinearLayout(context).apply {
        orientation = LinearLayout.VERTICAL
        setPadding(gutter, Ui.dp(context, 12), gutter, Ui.dp(context, 24))
    }

    private fun header() = FrameLayout(context).apply {
        addView(Ui.label(context, "Avatarım", 34f, bold = true), FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START or Gravity.BOTTOM))
        addView(Ui.iconButton(context, Icon.Kind.TOOLS, Ui.subtle(context), Ui.text(context), 44, "Geliştirici araçları").apply { setOnClickListener { go.tools() } },
            FrameLayout.LayoutParams(Ui.dp(context, 44), Ui.dp(context, 44), Gravity.END or Gravity.TOP))
        minimumHeight = Ui.dp(context, 96)
    }

    private fun content(current: AvatarLibrary.Entry, avatar: File): View = column().apply {
        addView(header())

        // The avatar, alive, in a square with rounded corners (a mask on top rounds it: a drawing surface cannot be clipped).
        val hero = object : FrameLayout(context) {
            override fun onMeasure(widthSpec: Int, heightSpec: Int) = super.onMeasure(widthSpec, widthSpec)
        }
        hero.setBackgroundColor(Color.BLACK)
        if (preparing) {
            hero.addView(ProgressBar(context), FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.CENTER))
        } else {
            val view = AvatarView(context, avatar.absolutePath, res, "ev", inputs, shapeNames)
            avatarView = view
            hero.addView(view, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
            hero.addView(Ui.chip(context, "Canlı", Color.argb(120, 0, 0, 0), Color.WHITE),
                FrameLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT, Gravity.START or Gravity.TOP).apply { setMargins(Ui.dp(context, 12), Ui.dp(context, 12), 0, 0) })
        }
        hero.addView(ShapeMask(context, Ui.background(context), Ui.dp(context, 20).toFloat()), FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT))
        hero.setOnClickListener { go.speak(avatar) }
        addView(hero, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 12) })

        // Which avatar this is, and what else can be done with it.
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            addView(LinearLayout(context).apply {
                orientation = LinearLayout.VERTICAL
                addView(Ui.label(context, current.title, 17f, bold = true).apply { maxLines = 1; ellipsize = android.text.TextUtils.TruncateAt.END })
                addView(Ui.label(context, current.summary, 15f, Ui.secondary(context)).apply { setPadding(0, Ui.dp(context, 3), 0, 0) })
            }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
            addView(Ui.iconButton(context, Icon.Kind.MORE, Ui.subtle(context), Ui.secondary(context), 40, "Avatar seçenekleri").apply {
                setOnClickListener { choices(it, current) }
            }, LinearLayout.LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40)))
        }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 16) })

        addView(LinearLayout(context).apply {
            addView(Ui.primaryButton(context, "Konuştur", Icon.Kind.PLAY).apply { setOnClickListener { go.speak(avatar) } },
                LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginEnd = Ui.dp(context, 6) })
            addView(Ui.secondaryButton(context, "Yeni avatar", Icon.Kind.FILM).apply { setOnClickListener { go.newAvatar() } },
                LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 6) })
        }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 16) })

        if (library.avatars.size > 1) {
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                addView(Ui.label(context, "Avatarlarım", 15f, Ui.secondary(context)), LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
                addView(Ui.label(context, "Düzenle", 15f, Color.rgb(64, 158, 242), bold = true).apply {
                    gravity = Gravity.CENTER_VERTICAL or Gravity.END
                    minHeight = Ui.dp(context, 48)
                    setPadding(Ui.dp(context, 16), 0, 0, 0)
                    contentDescription = "Avatarların sırasını ve adlarını düzenle"
                    setOnClickListener { ArrangeSheet(context, library) { rebuild() } }
                })
            }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
            // Every avatar made on this phone; a touch brings it to the top. Hold for more.
            val row = LinearLayout(context)
            for (entry in library.avatars) row.addView(tile(entry, entry.id == current.id), LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginEnd = Ui.dp(context, 12) })
            addView(HorizontalScrollView(context).apply {
                isHorizontalScrollBarEnabled = false
                clipToPadding = false
                setPadding(gutter, 0, gutter, 0)
                addView(row)
            }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { setMargins(-gutter, 0, -gutter, 0) })
        }

        if (library.unfinished.isNotEmpty()) {
            addView(sectionTitle("Avatarı oluşturulmamış çekimler"))
            for (entry in library.unfinished) addView(unfinishedRow(entry), LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 8) })
        }
    }

    private fun sectionTitle(text: String) = Ui.label(context, text, 15f, Ui.secondary(context)).apply { setPadding(0, Ui.dp(context, 24), 0, 0) }

    private fun picture(file: File?, widthDp: Int, heightDp: Int, radiusDp: Int) = ImageView(context).apply {
        scaleType = ImageView.ScaleType.CENTER_CROP
        setBackgroundColor(Ui.subtle(context))
        clipToOutline = true
        outlineProvider = object : ViewOutlineProvider() {
            override fun getOutline(view: View, outline: Outline) = outline.setRoundRect(0, 0, view.width, view.height, Ui.dp(context, radiusDp).toFloat())
        }
        layoutParams = LinearLayout.LayoutParams(Ui.dp(context, widthDp), Ui.dp(context, heightDp))
        if (file != null) thread {
            // Small and upright: photos carry a tag saying which way is up.
            val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeFile(file.path, options)
            options.inSampleSize = maxOf(1, minOf(options.outWidth, options.outHeight) / 300)
            options.inJustDecodeBounds = false
            var bitmap = BitmapFactory.decodeFile(file.path, options) ?: return@thread
            val turn = when (runCatching { android.media.ExifInterface(file.path).getAttributeInt(android.media.ExifInterface.TAG_ORIENTATION, 1) }.getOrDefault(1)) {
                6 -> 90f; 3 -> 180f; 8 -> 270f; else -> 0f
            }
            if (turn != 0f) bitmap = android.graphics.Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height, android.graphics.Matrix().apply { postRotate(turn) }, true)
            post { setImageBitmap(bitmap) }
        }
    }

    /** One avatar in the row: its picture, ringed when it is the one shown above. */
    private fun tile(entry: AvatarLibrary.Entry, selected: Boolean) = LinearLayout(context).apply {
        orientation = LinearLayout.VERTICAL
        gravity = Gravity.CENTER_HORIZONTAL
        addView(FrameLayout(context).apply {
            addView(picture(entry.picture, 76, 95, 14))
            foreground = Ui.rounded(Color.TRANSPARENT, Ui.dp(context, 14).toFloat(),
                if (selected) Ui.text(context) else Ui.subtle(context), Ui.dp(context, if (selected) 3f else 1f))
        })
        addView(Ui.label(context, entry.title, 11f, if (selected) Ui.text(context) else Ui.secondary(context)).apply {
            setPadding(0, Ui.dp(context, 6), 0, 0)
            maxLines = 1
            maxWidth = Ui.dp(context, 84)
            ellipsize = android.text.TextUtils.TruncateAt.END
        })
        contentDescription = "${entry.title} avatarı" + if (selected) ", gösteriliyor" else ""
        setOnClickListener {
            library.selectedId = entry.id
            rebuild()
        }
        setOnLongClickListener { anchor ->
            choices(anchor, entry)
            true
        }
    }

    /** What can be done with an avatar: the Mac app's side bar menu, and making it again. */
    private fun choices(anchor: View, entry: AvatarLibrary.Entry) = PopupMenu(context, anchor).apply {
        menu.add(0, 1, 0, "Ayrıntılar…")
        menu.add(0, 2, 1, "Adını değiştir…")
        if (entry.photos.isNotEmpty() || entry.film != null) menu.add(0, 3, 2, if (entry.film != null) "Aynı videodan yeniden oluştur" else "Aynı fotoğraflarla yeniden oluştur")
        menu.add(0, 4, 3, "Sil")
        setOnMenuItemClickListener { item ->
            when (item.itemId) {
                1 -> DetailsSheet(context, entry)
                2 -> rename(entry)
                3 -> confirmRemake(entry)
                4 -> confirmDelete(entry)
            }
            true
        }
    }.show()

    private fun rename(entry: AvatarLibrary.Entry) {
        val field = EditText(context).apply {
            setText(entry.name ?: "")
            setSelection(text.length)
            hint = "Ad"
            isSingleLine = true
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_CAP_WORDS
        }
        val dialog = AlertDialog.Builder(context)
            .setTitle("Avatarın adını değiştir")
            .setMessage("Şimdiki adı: ${entry.title}")
            .setView(FrameLayout(context).apply { setPadding(gutter, 0, gutter, 0); addView(field) })
            .setPositiveButton("Kaydet") { _, _ ->
                library.rename(entry, field.text.toString())?.let { android.widget.Toast.makeText(context, "Ad değiştirilemedi: $it", android.widget.Toast.LENGTH_LONG).show() }
                rebuild()
            }
            .setNegativeButton("Vazgeç", null).create()
        dialog.window?.setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE)
        dialog.show()
        field.requestFocus()
    }

    /** A capture without an avatar: a touch makes it. */
    private fun unfinishedRow(entry: AvatarLibrary.Entry) = LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        background = Ui.pressable(Ui.subtle(context), Ui.dp(context, 12).toFloat(), Ui.dark(context))
        setPadding(Ui.dp(context, 12), Ui.dp(context, 8), Ui.dp(context, 4), Ui.dp(context, 8))
        addView(picture(entry.picture, 40, 52, 8))
        addView(LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(Ui.dp(context, 12), 0, 0, 0)
            addView(Ui.label(context, Ui.day(entry.date), 16f))
            addView(Ui.label(context, "Avatarı oluşturmak için dokunun", 13f, Ui.secondary(context)).apply { setPadding(0, Ui.dp(context, 3), 0, 0) })
        }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
        addView(Ui.iconButton(context, Icon.Kind.MORE, Color.TRANSPARENT, Ui.secondary(context), 40, "Çekim seçenekleri").apply {
            setOnClickListener { anchor ->
                PopupMenu(context, anchor).apply {
                    menu.add(0, 1, 0, "Avatarı oluştur")
                    menu.add(0, 2, 1, "Çekimi sil")
                    setOnMenuItemClickListener { item -> if (item.itemId == 1) go.process(entry.folder) else confirmDelete(entry); true }
                }.show()
            }
        }, LinearLayout.LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40)))
        setOnClickListener { go.process(entry.folder) }
    }

    /**
     * The video (or the photos) of every capture stays on the phone, so its avatar can be made again from them: with the
     * method as it is today, which may have changed since the avatar was made.
     */
    private fun confirmRemake(entry: AvatarLibrary.Entry) {
        AlertDialog.Builder(context)
            .setTitle("Avatar yeniden oluşturulsun mu?")
            .setMessage("${Ui.day(entry.date)} tarihli çekimin ${if (entry.film != null) "videosundan" else "${entry.photos.size} fotoğrafından"} avatar yeniden oluşturulur ve şimdikinin yerini alır. Yeni çekim gerekmez.")
            .setPositiveButton("Yeniden oluştur") { _, _ -> go.process(entry.folder) }
            .setNegativeButton("Vazgeç", null)
            .show()
    }

    private fun confirmDelete(entry: AvatarLibrary.Entry) {
        AlertDialog.Builder(context)
            .setTitle(if (entry.avatar != null) "Bu avatar silinsin mi?" else "Bu çekim silinsin mi?")
            .setMessage(if (entry.ready) "${entry.title} avatarı bu telefondan silinir. Geri gelmesi için uygulamanın yeniden yüklenmesi gerekir."
                else if (entry.fromMac) "${entry.title} avatarı bu telefondan silinir; Mac'teki kalır."
                else "${Ui.day(entry.date)} tarihli çekimin " + (if (entry.film != null) "videosu" else "fotoğrafları") + (if (entry.avatar != null) " ve avatarı" else "") + " bu telefondan silinir. Geri alınamaz.")
            .setPositiveButton("Sil") { _, _ ->
                stopDrawing()           // nothing may be drawing from the folder that is about to go
                library.delete(entry)
                rebuild()
            }
            .setNegativeButton("Vazgeç", null)
            .show()
    }

    /** The first start: the avatars that come with the app are on their way. */
    private fun arrivingState(so: Pair<Int, Int>): View = column().apply {
        addView(header())
        addView(LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setPadding(0, 0, 0, Ui.dp(context, 96))
            addView(ProgressBar(context), LinearLayout.LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40)))
            arrivingWords.text = arrivingText(so.first, so.second)
            (arrivingWords.parent as? android.view.ViewGroup)?.removeView(arrivingWords)
            addView(arrivingWords, LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 16) })
        }, LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f))
    }

    /** No avatar yet: an invitation. */
    private fun emptyState(): View = column().apply {
        addView(header())
        addView(LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setPadding(Ui.dp(context, 12), 0, Ui.dp(context, 12), Ui.dp(context, 48))
            addView(Ui.label(context, "İlk avatarınızı oluşturun", 22f, bold = true).apply { gravity = Gravity.CENTER })
            addView(Ui.label(context, "Yarım dakikalık bir video çekin ya da galeriden seçin. Avatarınız bu telefonda hazırlanır.", 16f, Ui.secondary(context)).apply {
                gravity = Gravity.CENTER
                setLineSpacing(0f, 1.25f)
                setPadding(0, Ui.dp(context, 10), 0, Ui.dp(context, 24))
            })
            addView(Ui.primaryButton(context, "Başla", Icon.Kind.FILM).apply { setOnClickListener { go.newAvatar() } }, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            library.unfinished.firstOrNull()?.let { waiting ->
                // Photos are on the phone but their avatar was never made (or failed).
                addView(Ui.secondaryButton(context, "Son çekimden oluştur (${Ui.day(waiting.date)})").apply { setOnClickListener { go.process(waiting.folder) } },
                    LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
            }
        }, LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f))
    }
}
