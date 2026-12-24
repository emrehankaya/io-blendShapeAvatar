package com.emrehan.avatarproto

import android.annotation.SuppressLint
import android.app.Dialog
import android.content.Context
import android.graphics.BitmapFactory
import android.graphics.Color
import android.graphics.Outline
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup.LayoutParams.MATCH_PARENT
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.view.ViewOutlineProvider
import android.view.WindowInsets
import android.view.WindowManager
import android.view.inputmethod.EditorInfo
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Toast
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui

/**
 * The avatars as a list: dragged by the handle to another place, renamed by touching the name (the iPhone app's
 * ArrangeAvatarsSheet.swift). A sheet over the screen; what was changed is kept when it closes, however it closes.
 */
class ArrangeSheet(private val context: Context, private val library: AvatarLibrary, onClosed: () -> Unit) {
    private class Row(val entry: AvatarLibrary.Entry, val view: View, val name: EditText)

    private val dialog = Dialog(context, android.R.style.Theme_Translucent_NoTitleBar)
    private val list = LinearLayout(context).apply { orientation = LinearLayout.VERTICAL }
    private val rows = library.avatars.map(::row).toMutableList()

    init {
        val gutter = Ui.dp(context, 20)
        for (row in rows) list.addView(row.view)
        val body = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(gutter, 0, gutter, gutter)
            addView(list)
            addView(Ui.label(context, "Sırayı değiştirmek için sağdaki tutamacı sürükleyin, adı değiştirmek için üstüne dokunun.", 13f, Ui.secondary(context)).apply {
                setPadding(0, Ui.dp(context, 12), 0, 0)
                setLineSpacing(0f, 1.2f)
            })
        }
        val sheet = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            val r = Ui.dp(context, 24).toFloat()
            background = GradientDrawable().apply { setColor(Ui.background(context)); cornerRadii = floatArrayOf(r, r, r, r, 0f, 0f, 0f, 0f) }
            isClickable = true                          // a touch on the sheet is not a touch beside it
            isFocusableInTouchMode = true               // the first name does not take the keyboard by itself
            addView(LinearLayout(context).apply {
                gravity = Gravity.CENTER_VERTICAL
                setPadding(gutter, Ui.dp(context, 14), gutter, Ui.dp(context, 8))
                addView(Ui.label(context, "Avatarlarım", 22f, bold = true), LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f))
                addView(Ui.label(context, "Bitti", 17f, bold = true).apply {
                    gravity = Gravity.CENTER
                    minHeight = Ui.dp(context, 48)
                    setPadding(Ui.dp(context, 16), 0, 0, 0)
                    setOnClickListener { dialog.dismiss() }
                })
            })
            addView(ScrollView(context).apply { addView(body) }, LinearLayout.LayoutParams(MATCH_PARENT, 0, 1f))
        }
        dialog.setContentView(FrameLayout(context).apply {
            setBackgroundColor(Color.argb(115, 0, 0, 0))
            setOnClickListener { dialog.dismiss() }
            addView(sheet, FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT).apply { topMargin = Ui.dp(context, 64) })
            setOnApplyWindowInsetsListener { _, insets ->
                if (Build.VERSION.SDK_INT >= 30) sheet.setPadding(0, 0, 0, insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.ime()).bottom)
                insets
            }
        })
        dialog.window?.apply {
            setLayout(MATCH_PARENT, MATCH_PARENT)
            if (Build.VERSION.SDK_INT >= 30) setDecorFitsSystemWindows(false)
            @Suppress("DEPRECATION") setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE or WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN)
            statusBarColor = Color.TRANSPARENT
            navigationBarColor = Color.TRANSPARENT
            setWindowAnimations(android.R.style.Animation_InputMethod)
        }
        dialog.setOnDismissListener {
            for (row in rows) if (row.name.text.toString() != (row.entry.name ?: "")) {
                library.rename(row.entry, row.name.text.toString())?.let { Toast.makeText(context, "Ad değiştirilemedi: $it", Toast.LENGTH_LONG).show() }
            }
            onClosed()
        }
        dialog.show()
    }

    private fun row(entry: AvatarLibrary.Entry): Row {
        val name = EditText(context).apply {
            setText(entry.name ?: "")
            hint = entry.title
            setHintTextColor(Ui.faint(context))
            setTextColor(Ui.text(context))
            textSize = 16f
            background = null
            setPadding(0, 0, 0, 0)
            isSingleLine = true
            imeOptions = EditorInfo.IME_ACTION_DONE
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_CAP_WORDS or android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        }
        val handle = View(context).apply {
            background = android.graphics.drawable.InsetDrawable(Icon(Icon.Kind.HANDLE, Ui.faint(context)), Ui.dp(context, 13))
            contentDescription = "${entry.title}: sırasını değiştirmek için sürükleyin"
        }
        val view = LinearLayout(context).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, Ui.dp(context, 8), 0, Ui.dp(context, 8))
            setBackgroundColor(Ui.background(context))
            addView(ImageView(context).apply {
                scaleType = ImageView.ScaleType.CENTER_CROP
                setBackgroundColor(Ui.subtle(context))
                entry.picture?.let { setImageBitmap(BitmapFactory.decodeFile(it.path, BitmapFactory.Options().apply { inSampleSize = if (entry.thumbnail == null) 8 else 2 })) }
                clipToOutline = true
                outlineProvider = object : ViewOutlineProvider() {
                    override fun getOutline(view: View, outline: Outline) = outline.setRoundRect(0, 0, view.width, view.height, Ui.dp(context, 9).toFloat())
                }
            }, LinearLayout.LayoutParams(Ui.dp(context, 44), Ui.dp(context, 55)))
            addView(LinearLayout(context).apply {
                orientation = LinearLayout.VERTICAL
                addView(name, LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT))
                addView(Ui.label(context, entry.summary, 13f, Ui.secondary(context)).apply { maxLines = 1; ellipsize = android.text.TextUtils.TruncateAt.END; setPadding(0, Ui.dp(context, 3), 0, 0) })
            }, LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f).apply { marginStart = Ui.dp(context, 12) })
            addView(handle, LinearLayout.LayoutParams(Ui.dp(context, 48), Ui.dp(context, 48)))
        }
        return Row(entry, view, name).also { drag(handle, it) }
    }

    /** The row follows the finger; when it is past the middle of a neighbour, that one goes to the row's other side. */
    @SuppressLint("ClickableViewAccessibility")
    private fun drag(handle: View, row: Row) {
        var from = 0f
        handle.setOnTouchListener { _, event ->
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    from = event.rawY
                    row.view.elevation = Ui.dp(context, 8).toFloat()
                    list.requestDisallowInterceptTouchEvent(true)       // the list does not scroll meanwhile
                }
                MotionEvent.ACTION_MOVE -> {
                    while (true) {
                        val at = rows.indexOf(row)
                        val moved = event.rawY - from
                        val step = if (moved > 0) 1 else -1
                        val other = rows.getOrNull(at + step) ?: break
                        val height = other.view.height.toFloat()
                        if (Math.abs(moved) < height / 2) break
                        rows.removeAt(at + step)
                        rows.add(at, other)
                        list.removeView(other.view)                     // (the neighbour is moved: taken out itself, the row would lose the finger)
                        list.addView(other.view, at)
                        from += step * height
                    }
                    row.view.translationY = event.rawY - from
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    row.view.animate().translationY(0f).setDuration(120).start()
                    row.view.elevation = 0f
                    val ids = rows.map { it.entry.id }
                    if (ids != library.avatars.map { it.id }) library.arrange(ids)
                }
            }
            true
        }
    }
}
