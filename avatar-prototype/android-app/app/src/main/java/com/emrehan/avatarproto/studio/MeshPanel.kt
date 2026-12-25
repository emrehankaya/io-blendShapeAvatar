package com.emrehan.avatarproto.studio

import android.content.Context
import android.graphics.Color
import android.view.Gravity
import android.view.View
import android.view.ViewGroup.LayoutParams.WRAP_CONTENT
import android.widget.LinearLayout
import android.widget.ScrollView
import com.emrehan.avatarproto.ui.Icon
import com.emrehan.avatarproto.ui.Ui

/** The choice of view over the avatar, and what the mesh is made of while it is shown (the Mac and iPhone apps' MeshPanel.swift). */
class MeshPanel(context: Context, private val studio: StudioModel, private val shapes: Int) : LinearLayout(context) {
    private var open = false
    private val pills = LinearLayout(context)
    private val counts = Ui.label(context, "", 12.5f, Color.WHITE)
    private val table = LinearLayout(context).apply { orientation = VERTICAL }
    /** The most the table may take of the screen's height, pixels; the rest scrolls. */
    var most = Int.MAX_VALUE
        set(value) { if (field != value) { field = value; holder.requestLayout() } }
    private val holder = object : ScrollView(context) {
        override fun onMeasure(widthSpec: Int, heightSpec: Int) =
            super.onMeasure(widthSpec, if (most == Int.MAX_VALUE) heightSpec else MeasureSpec.makeMeasureSpec(most, MeasureSpec.AT_MOST))
    }

    init {
        orientation = VERTICAL
        gravity = Gravity.START
        val pad = Ui.dp(context, 13)
        table.setPadding(pad, pad, pad, pad)
        holder.background = Ui.rounded(Color.argb(165, 0, 0, 0), Ui.dp(context, 13).toFloat())
        holder.addView(table)
        addView(holder, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { bottomMargin = Ui.dp(context, 8) })
        counts.apply {
            gravity = Gravity.CENTER_VERTICAL
            minHeight = Ui.dp(context, 30)
            setPadding(Ui.dp(context, 12), 0, Ui.dp(context, 12), 0)
            background = Ui.rounded(Color.argb(128, 0, 0, 0), Ui.dp(context, 15).toFloat())
            isClickable = true
            setOnClickListener { open = !open; show() }
        }
        addView(counts, LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { bottomMargin = Ui.dp(context, 8) })
        val rim = Ui.dp(context, 3)
        pills.setPadding(rim, rim, rim, rim)
        pills.background = Ui.rounded(Color.argb(128, 0, 0, 0), Ui.dp(context, 18).toFloat())
        addView(pills, LayoutParams(WRAP_CONTENT, WRAP_CONTENT))
        show()
    }

    fun show() {
        // With his whole body in the picture the feet stand down here: the mesh, unless it is shown, is in the filters' menu then.
        visibility = if (studio.bodyView == BodyView.OFF || studio.meshView != MeshView.OFF) View.VISIBLE else View.GONE
        pills.removeAllViews()
        for (item in MeshView.entries) {
            val on = item == studio.meshView
            pills.addView(Ui.label(context, item.label, 13f, if (on) Color.BLACK else Color.WHITE).apply {
                typeface = android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL)
                gravity = Gravity.CENTER
                maxLines = 1
                minHeight = Ui.dp(context, 30)
                setPadding(Ui.dp(context, 11), 0, Ui.dp(context, 11), 0)
                background = if (on) Ui.rounded(Color.WHITE, Ui.dp(context, 15).toFloat()) else null
                contentDescription = item.help
                isSelected = on
                isClickable = true
                setOnClickListener { studio.meshView = item; show() }
            })
        }
        val parts = studio.meshParts
        val shown = studio.meshView != MeshView.OFF && parts.isNotEmpty()
        counts.visibility = if (shown) View.VISIBLE else View.GONE
        holder.visibility = if (shown && open) View.VISIBLE else View.GONE
        if (!shown) return
        counts.text = Ui.withIcon(context, "${Ui.count(parts.sumOf { it.vertices })} vertex · ${Ui.count(parts.sumOf { it.triangles })} üçgen", if (open) Icon.Kind.DOWN else Icon.Kind.UP, Color.WHITE, 11)
        table.removeAllViews()
        if (!open) return
        table.addView(LinearLayout(context).apply {
            for ((what, count) in listOf("vertex" to parts.sumOf { it.vertices }, "üçgen" to parts.sumOf { it.triangles }, "blendshape" to shapes)) addView(LinearLayout(context).apply {
                orientation = VERTICAL
                addView(Ui.label(context, Ui.count(count), 18f, Color.WHITE, bold = true), LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { marginEnd = Ui.dp(context, 18) })
                addView(Ui.label(context, what, 11.5f, PALE), LayoutParams(WRAP_CONTENT, WRAP_CONTENT).apply { topMargin = Ui.dp(context, 2) })
            })
        })
        rule()
        row(null, "Parça", "Vertex", "Üçgen", PALE)
        for (p in parts) row(p.color, p.label, Ui.count(p.vertices), Ui.count(p.triangles), Color.WHITE)
        rule()
        table.addView(Ui.label(context, "Ayrı nokta: ${Ui.count(parts.sumOf { it.points })}\nBlendshape'lerin oynattığı: ${Ui.count(parts.sumOf { it.moved })} vertex", 12f, Color.argb(200, 255, 255, 255))
            .apply { setLineSpacing(0f, 1.25f) })
    }

    private fun rule() = table.addView(View(context).apply { setBackgroundColor(Color.argb(64, 255, 255, 255)) },
        LayoutParams(Ui.dp(context, 262), Ui.dp(context, 1)).apply { topMargin = Ui.dp(context, 9); bottomMargin = Ui.dp(context, 8) })

    private fun row(color: Int?, name: String, vertices: String, triangles: String, ink: Int) = table.addView(LinearLayout(context).apply {
        gravity = Gravity.CENTER_VERTICAL
        setPadding(0, Ui.dp(context, 2.5f), 0, Ui.dp(context, 2.5f))
        val dot = Ui.dp(context, 8)
        if (color != null) addView(View(context).apply { background = Ui.rounded(color, dot / 2f) }, LayoutParams(dot, dot).apply { marginEnd = Ui.dp(context, 6) })
        addView(Ui.label(context, name, 12f, ink).apply { maxLines = 1 }, LayoutParams(0, WRAP_CONTENT, 1f))
        for (figure in listOf(vertices, triangles)) addView(Ui.label(context, figure, 12f, ink).apply { gravity = Gravity.END; fontFeatureSettings = "tnum" }, LayoutParams(Ui.dp(context, 58), WRAP_CONTENT))
    }, LayoutParams(Ui.dp(context, 262), WRAP_CONTENT))

    private companion object { val PALE = Color.argb(160, 255, 255, 255) }
}
