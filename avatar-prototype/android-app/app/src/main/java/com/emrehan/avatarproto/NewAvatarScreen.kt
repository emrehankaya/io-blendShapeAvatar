package com.emrehan.avatarproto

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.net.Uri
import android.os.Build
import android.provider.MediaStore
import android.util.Log
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.ScrollView
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui
import java.io.File
import kotlin.concurrent.thread

/**
 * Where a new avatar begins (the iPhone app's NewAvatarScreen.swift, the Mac app's "Videodan yeni avatar"): what will be
 * filmed, how to film it well, and the two ways to a video: filming it now, with guidance, or taking one from the gallery.
 */
class NewAvatarScreen(context: Context, private val root: File, private val onFilm: () -> Unit, private val onVideo: (File) -> Unit, private val onBack: () -> Unit) : LinearLayout(context) {
    private val gutter = Ui.dp(context, 20)
    private var waiting: AlertDialog? = null

    init {
        orientation = VERTICAL
        setBackgroundColor(Ui.background(context))
        addView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(Ui.dp(context, 12), Ui.dp(context, 8), gutter, Ui.dp(context, 8))
            addView(Ui.iconButton(context, Icon.Kind.BACK, Color.TRANSPARENT, Ui.text(context), 44, "Geri").apply { setOnClickListener { onBack() } }, LayoutParams(Ui.dp(context, 44), Ui.dp(context, 44)))
            addView(Ui.label(context, "Videodan yeni avatar", 20f, bold = true).apply { setPadding(Ui.dp(context, 8), 0, 0, 0) })
        })
        addView(ScrollView(context).apply {
            addView(LinearLayout(context).apply {
                orientation = VERTICAL
                setPadding(gutter, Ui.dp(context, 8), gutter, Ui.dp(context, 20))
                addView(Ui.label(context, "40 saniyelik bir video yeter. Avatarınız bu telefonda hazırlanır; videonuz telefondan çıkmaz.", 16f, Ui.secondary(context)).apply { setLineSpacing(0f, 1.25f) })
                addView(LinearLayout(context).apply {
                    orientation = VERTICAL
                    background = Ui.rounded(Ui.card(context), Ui.dp(context, 20).toFloat())
                    Ui.dp(context, 16).let { setPadding(it, it, it, it) }
                    part(1, Icon.Kind.FACE, "Önden", "Kameraya düz bakın, yüzünüz gevşek, ağzınız kapalı")
                    part(2, Icon.Kind.HEAD, "İki yan", "Başınızı yavaşça bir yana, sonra öbür yana çevirin; kulaklarınız görünsün")
                    part(3, Icon.Kind.DOWN, "Alttan", "Başınız dik dururken telefonu aşağı indirin")
                    part(4, Icon.Kind.PERSON, "Tepeden", "Telefon göz hizasındayken başınızı yavaşça öne eğin; saçınızın tepesi görünsün")
                    part(5, Icon.Kind.MASKS, "Dişler", "Göz hizasında, dişleriniz birbirine değerken geniş gülümseyin", last = true)
                }, below(24))
                addView(Ui.label(context, "İyi bir çekim için", 17f, bold = true), below(24))
                tip(Icon.Kind.SUN, "Işık yumuşak olsun ve her yönden gelsin. Tek yandan gelen lamba yüzün yarısını koyu bırakır.")
                tip(Icon.Kind.HOURGLASS, "Yavaş dönün: hızlı dönünce görüntü bulanır.")
                tip(Icon.Kind.PERSON, "Saçınız yüzünüzü ve kulaklarınızı kapatmasın, gözlüğünüzü çıkarın.")
            })
        }, LayoutParams(MATCH_PARENT, 0, 1f))
        addView(LinearLayout(context).apply {
            orientation = VERTICAL
            setPadding(gutter, Ui.dp(context, 12), gutter, Ui.dp(context, 12))
            addView(Ui.primaryButton(context, "Videoyu çek", Icon.Kind.RECORD).apply { setOnClickListener { onFilm() } }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))
            addView(Ui.secondaryButton(context, "Galeriden video seç", Icon.Kind.FILM).apply { setOnClickListener { pick() } }, LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 10) })
        })
    }

    private fun below(space: Int) = LayoutParams(MATCH_PARENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, space) }

    private fun LinearLayout.part(number: Int, icon: Icon.Kind, name: String, words: String, last: Boolean = false) = addView(LinearLayout(context).apply {
        addView(LinearLayout(context).apply {
            orientation = VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            addView(FrameLayout(context).apply {
                background = Ui.rounded(Ui.tint(Ui.accent, 0.14f), Ui.dp(context, 20).toFloat())
                addView(View(context).apply { background = Icon(icon, Ui.accent) }, FrameLayout.LayoutParams(Ui.dp(context, 20), Ui.dp(context, 20), Gravity.CENTER))
            }, LayoutParams(Ui.dp(context, 40), Ui.dp(context, 40)))
            if (!last) addView(View(context).apply { setBackgroundColor(Ui.line(context)) }, LayoutParams(Ui.dp(context, 1.5f), 0, 1f))
        }, LayoutParams(Ui.dp(context, 40), MATCH_PARENT))
        addView(LinearLayout(context).apply {
            orientation = VERTICAL
            setPadding(Ui.dp(context, 14), Ui.dp(context, 2), 0, if (last) 0 else Ui.dp(context, 18))
            minimumHeight = Ui.dp(context, 40)
            addView(Ui.label(context, "$number. $name", 16.5f, bold = true))
            addView(Ui.label(context, words, 14.5f, Ui.secondary(context)).apply { setPadding(0, Ui.dp(context, 4), 0, 0); setLineSpacing(0f, 1.2f) })
        }, LayoutParams(0, WRAP_CONTENT, 1f))
    }, LayoutParams(MATCH_PARENT, WRAP_CONTENT))

    private fun LinearLayout.tip(icon: Icon.Kind, words: String) = addView(LinearLayout(context).apply {
        addView(View(context).apply { background = Icon(icon, Ui.warn) }, LayoutParams(Ui.dp(context, 20), Ui.dp(context, 20)).apply { marginEnd = Ui.dp(context, 14) })
        addView(Ui.label(context, words, 14.5f).apply { setLineSpacing(0f, 1.2f) }, LayoutParams(0, WRAP_CONTENT, 1f))
    }, below(14))

    private fun pick() {
        val ask = if (Build.VERSION.SDK_INT >= 33) Intent(MediaStore.ACTION_PICK_IMAGES).setType("video/*")
            else Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("video/*")
        runCatching { (context as Activity).startActivityForResult(ask, PICK_VIDEO) }.onFailure { tell("Galeri açılamadı.") }
    }

    /** The video picked in the gallery: copied into a new session. */
    fun videoPicked(uri: Uri) {
        waiting = AlertDialog.Builder(context).setCancelable(false).setView(LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            Ui.dp(context, 24).let { setPadding(it, it, it, it) }
            addView(ProgressBar(context), LayoutParams(Ui.dp(context, 28), Ui.dp(context, 28)))
            addView(Ui.label(context, "Video alınıyor…", 16f).apply { setPadding(Ui.dp(context, 16), 0, 0, 0) })
        }).show()
        thread(name = "bring-video") {
            val brought = runCatching { FilmInfo.bring(context, uri, root) }
            post {
                waiting?.dismiss()
                brought.onSuccess { Log.i("AvatarProto", "BRING ${it.name}"); onVideo(it) }.onFailure { tell(it.message ?: "bilinmeyen hata") }
            }
        }
    }

    private fun tell(why: String) { AlertDialog.Builder(context).setTitle("Video alınamadı").setMessage(why).setPositiveButton("Tamam", null).show() }

    companion object { const val PICK_VIDEO = 8 }
}
