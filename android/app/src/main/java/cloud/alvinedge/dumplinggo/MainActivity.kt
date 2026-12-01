// SPDX-License-Identifier: Apache-2.0
package cloud.alvinedge.dumplinggo

import android.Manifest
import android.app.Activity
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.content.res.ColorStateList
import android.os.Bundle
import android.text.Editable
import android.text.InputFilter
import android.text.TextWatcher
import android.view.Gravity
import android.view.View
import android.view.WindowInsets
import android.widget.Button
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import cloud.alvinedge.dumplinggo.ble.BleDevice
import cloud.alvinedge.dumplinggo.ble.BleLanguage
import cloud.alvinedge.dumplinggo.ble.BleListener
import cloud.alvinedge.dumplinggo.ble.BleState
import cloud.alvinedge.dumplinggo.ble.BleTurn
import cloud.alvinedge.dumplinggo.ble.DumplingBle
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeout

class MainActivity : Activity(), BleListener {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val translation = OfflineTranslation()
    private lateinit var bluetooth: DumplingBle
    private lateinit var speech: PhoneSpeech
    private lateinit var content: LinearLayout
    private lateinit var tabs: LinearLayout

    private var page = Page.TRANSLATE
    private var pair = BleLanguage.EN
    private var reverse = false
    private var input = ""
    private var original = ""
    private var result = ""
    private var resultLanguage = ""
    private var googleResult = false
    private var libre: LibreTranslation? = null
    private var editedEndpoint = ""
    private var showProviderDetails = false
    private var notice = ""
    private var bluetoothMessage = ""
    private var state = BleState.DISCONNECTED
    private var devices = emptyList<BleDevice>()
    private var activeTurn: BleTurn? = null
    private var work: Job? = null
    private var busy = false
    private var rebuilding = false
    private var inputView: EditText? = null
    private var noticeView: TextView? = null

    private enum class Page { TRANSLATE, DEVICE }

    private val dark get() = resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK ==
        Configuration.UI_MODE_NIGHT_YES
    private val background get() = color(if (dark) "#0B1512" else "#F4F8F6")
    private val card get() = color(if (dark) "#14241E" else "#FFFFFF")
    private val text get() = color(if (dark) "#EDF9F4" else "#142520")
    private val muted get() = color(if (dark) "#B0C6BE" else "#526760")
    private val jade get() = color(if (dark) "#39CEAD" else "#087F6D")
    private val jadePale get() = color(if (dark) "#153D34" else "#DBF3EA")
    private val onJade get() = color(if (dark) "#09251C" else "#FFFFFF")
    private val stroke get() = color(if (dark) "#31473F" else "#DDE9E3")

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val storedPair = getPreferences(MODE_PRIVATE).getString("pair", "EN")
        pair = BleLanguage.entries.firstOrNull { it.name == storedPair && it != BleLanguage.ZH } ?: BleLanguage.EN
        editedEndpoint = getPreferences(MODE_PRIVATE).getString("relay_endpoint", "").orEmpty()
        libre = editedEndpoint.takeIf(String::isNotBlank)?.let { runCatching { LibreTranslation(it) }.getOrNull() }
        page = if (savedInstanceState?.getBoolean("devices") == true) Page.DEVICE else Page.TRANSLATE
        speech = PhoneSpeech(this)
        bluetooth = DumplingBle(this, this, enableAutomaticDirection = PhoneSpeech.supportsAutomaticDirection(this))
        window.setDecorFitsSystemWindows(false)
        val root = stack().apply { setBackgroundColor(this@MainActivity.background) }
        root.setOnApplyWindowInsetsListener { view, insets ->
            val padding = insets.getInsets(WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout())
            val ime = insets.getInsets(WindowInsets.Type.ime())
            view.setPadding(padding.left, padding.top, padding.right, maxOf(padding.bottom, ime.bottom))
            insets
        }
        val scroll = ScrollView(this).apply {
            isFillViewport = true
            clipToPadding = false
        }
        content = stack().apply { setPadding(dp(20), dp(15), dp(20), dp(22)) }
        scroll.addView(content, FrameLayout.LayoutParams(-1, -2))
        root.addView(scroll, LinearLayout.LayoutParams(-1, 0, 1f))
        tabs = row().apply {
            setPadding(dp(14), dp(7), dp(14), dp(7))
            setBackgroundColor(card)
        }
        root.addView(tabs, LinearLayout.LayoutParams(-1, -2))
        setContentView(root)
        refresh()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        outState.putBoolean("devices", page == Page.DEVICE)
        super.onSaveInstanceState(outState)
    }

    override fun onDestroy() {
        scope.cancel()
        bluetooth.close()
        speech.close()
        translation.close()
        super.onDestroy()
    }

    private fun color(hex: String) = Color.parseColor(hex)
    private fun dp(value: Int) = (value * resources.displayMetrics.density + .5f).toInt()
    private fun stack() = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
    private fun row() = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
        isBaselineAligned = false
    }

    private fun shape(fill: Int, radius: Int, outline: Int? = null) = GradientDrawable().apply {
        setColor(fill)
        cornerRadius = dp(radius).toFloat()
        if (outline != null) setStroke(dp(1), outline)
    }

    private fun caption(value: String, size: Float, ink: Int = text, strong: Boolean = false) =
        TextView(this).apply {
            this.text = value
            setTextColor(ink)
            textSize = size
            typeface = Typeface.create(if (strong) "sans-serif-medium" else "sans-serif", Typeface.NORMAL)
            includeFontPadding = true
        }

    private fun heading(title: String, detail: String) {
        val header = row()
        header.addView(stack().apply {
            addView(caption(title, 32f, strong = true).apply { isAccessibilityHeading = true })
            addView(caption(detail, 15f, muted))
        }, LinearLayout.LayoutParams(0, -2, 1f))
        header.addView(ImageView(this).apply {
            setImageResource(R.drawable.brand_mark)
            importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        }, LinearLayout.LayoutParams(dp(58), dp(58)).apply { marginStart = dp(12) })
        append(content, header, 0)
    }

    private fun action(
        title: String,
        prominent: Boolean = false,
        selected: Boolean = false,
        enabled: Boolean = true,
        click: () -> Unit
    ) = Button(this).apply {
        text = title
        isAllCaps = false
        textSize = 15f
        typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL)
        minWidth = 0
        minimumWidth = 0
        minimumHeight = dp(48)
        setPadding(dp(12), dp(10), dp(12), dp(10))
        stateListAnimator = null
        isEnabled = enabled
        isSelected = selected
        setTextColor(if (!enabled) muted else if (prominent) onJade else if (selected) this@MainActivity.text else jade)
        val fill = if (!enabled) this@MainActivity.background else if (prominent) jade else if (selected) jadePale else card
        background = RippleDrawable(ColorStateList.valueOf(0x2878AB99), shape(fill, 18, if (prominent) null else stroke), null)
        setOnClickListener { click() }
    }

    private fun append(parent: LinearLayout, view: View, gap: Int = 12) {
        parent.addView(view, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(gap) })
    }

    private fun addSegment(group: LinearLayout, view: View, first: Boolean = false) {
        group.addView(view, LinearLayout.LayoutParams(0, -2, 1f).apply {
            if (!first) marginStart = dp(8)
        })
    }

    private fun card(tinted: Boolean = false) = stack().apply {
        background = shape(if (tinted) jadePale else card, 22, stroke)
        setPadding(dp(17), dp(14), dp(17), dp(14))
    }

    private fun refresh() {
        if (isFinishing || isDestroyed || !::content.isInitialized) return
        rebuilding = true
        content.removeAllViews()
        tabs.removeAllViews()
        inputView = null
        noticeView = null
        when (page) {
            Page.TRANSLATE -> renderTranslate()
            Page.DEVICE -> renderDevice()
        }
        addSegment(tabs, action("翻译", selected = page == Page.TRANSLATE) { changePage(Page.TRANSLATE) }, true)
        addSegment(tabs, action("设备", selected = page == Page.DEVICE) { changePage(Page.DEVICE) })
        rebuilding = false
    }

    private fun changePage(newPage: Page) {
        if (newPage != page) {
            page = newPage
            refresh()
        }
    }

    private fun renderTranslate() {
        heading("饺子游", "Dumpling Go")
        val selector = row()
        for (index in PAIRS.indices) {
            val language = PAIRS[index]
            addSegment(selector, action(language.title, selected = pair == language, enabled = !busy) {
                pair = language
                getPreferences(MODE_PRIVATE).edit().putString("pair", pair.name).apply()
                original = ""
                result = ""
                googleResult = false
                resultLanguage = ""
                notice = ""
                refresh()
            }, index == 0)
        }
        append(content, selector, 15)

        val source = if (reverse) pair else BleLanguage.ZH
        val target = if (reverse) BleLanguage.ZH else pair
        val inputCard = card()
        append(inputCard, caption(source.title, 15f, muted, true), 0)
        val edit = EditText(this).apply {
            hint = "输入要翻译的文字"
            contentDescription = "原文"
            setText(input)
            setTextColor(this@MainActivity.text)
            setHintTextColor(muted)
            textSize = 21f
            minLines = 2
            maxLines = 7
            gravity = Gravity.TOP or Gravity.START
            filters = arrayOf(InputFilter.LengthFilter(2_000))
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE
            setPadding(0, dp(6), 0, dp(3))
            background = null
            addTextChangedListener(object : TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
                override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                    if (!rebuilding) input = s?.toString().orEmpty()
                }
                override fun afterTextChanged(s: Editable?) = Unit
            })
        }
        inputView = edit
        append(inputCard, edit, 0)
        append(content, inputCard)

        val resultCard = card(true)
        val resultTitle = if (resultLanguage.isBlank()) "${target.title}译文" else resultLanguage
        append(resultCard, caption(resultTitle, 15f, muted, true), 0)
        if (original.isNotBlank()) append(resultCard, caption(original, 15f, muted), 5)
        val answer = caption(result.ifBlank { "译文将显示在这里" }, 23f, if (result.isBlank()) muted else text)
        if (result.isNotBlank()) answer.setTextIsSelectable(true)
        append(resultCard, answer, 6)
        if (result.isNotBlank() && googleResult) {
            val attribution = ImageView(this).apply {
                setImageResource(R.drawable.google_translate_attribution)
                contentDescription = getString(R.string.google_translation_attribution_description)
                scaleType = ImageView.ScaleType.FIT_START
            }
            resultCard.addView(attribution, LinearLayout.LayoutParams(dp(176), dp(16)).apply { topMargin = dp(8) })
        }
        append(content, resultCard)
        val controls = row()
        addSegment(controls, action("调换方向", enabled = !busy) {
            reverse = !reverse
            original = ""
            result = ""
            googleResult = false
            resultLanguage = ""
            refresh()
        }, true)
        addSegment(controls, action(getString(R.string.google_translation_action), prominent = true, enabled = !busy) { translateInput(source, target) })
        append(content, controls)
        addNotice()
        append(content, action("准备离线语言包", enabled = !busy) { prepareModels() }, 8)
    }

    private fun renderDevice() {
        heading("设备", "饺子游挂件")
        val status = card(state == BleState.READY)
        append(status, caption(state.title, 20f, strong = true), 0)
        if (bluetoothMessage.isNotBlank()) append(status, caption(bluetoothMessage, 15f, muted), 4)
        append(content, status, 18)
        when (state) {
            BleState.DISCONNECTED, BleState.ERROR, BleState.SCANNING -> {
                if (state == BleState.SCANNING) {
                    append(content, action("停止搜索") { bluetooth.stopScan() })
                } else {
                    append(content, action("搜索附近挂件", prominent = true) { scan() })
                }
                devices.forEach { device ->
                    append(content, action(device.name) {
                        bluetooth.connect(device.address)
                    }.apply { contentDescription = "连接 ${device.name}" }, 9)
                }
            }
            else -> append(content, action("断开连接") { bluetooth.disconnect() })
        }
        if (!hasPermission(Manifest.permission.RECORD_AUDIO)) {
            append(content, action("启用设备语音处理") {
                requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), AUDIO_PERMISSION)
            })
        }
        if (state == BleState.READY) {
            append(content, caption("先准备语言包，再在挂件上开始说话。", 15f, muted), 12)
        }
        renderProvider()
        addNotice()
        val credit = card()
        append(credit, caption("ALVIN EDGE CLOUD 出品", 16f, strong = true), 0)
        append(credit, caption("Copyright © 2026 ALVIN EDGE CLOUD. All Rights Reserved.", 13f, muted), 5)
        append(content, credit, 22)
    }

    private fun renderProvider() {
        val provider = card()
        append(provider, caption("译文回传", 19f, strong = true), 0)
        val summary = if (libre == null) "端上译文仅显示在手机上。" else "已启用自建服务，手机会发送识别后的原文。"
        append(provider, caption(summary, 15f, muted), 5)
        append(provider, action(if (showProviderDetails) "收起服务设置" else "翻译服务与隐私") {
            showProviderDetails = !showProviderDetails
            refresh()
        }, 9)
        if (showProviderDetails) {
            append(provider, caption("可启用兼容 LibreTranslate 的自建 HTTPS 服务，将译文和播报回传挂件。录音仍在手机上识别。", 14f, muted), 9)
            val endpoint = EditText(this).apply {
                contentDescription = "自建翻译服务地址"
                hint = "https://translate.example.com"
                setSingleLine()
                inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_VARIATION_URI
                filters = arrayOf(InputFilter.LengthFilter(1_000))
                setText(editedEndpoint)
                setTextColor(this@MainActivity.text)
                setHintTextColor(muted)
                addTextChangedListener(object : TextWatcher {
                    override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
                    override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                        if (!rebuilding) editedEndpoint = s?.toString().orEmpty()
                    }
                    override fun afterTextChanged(s: Editable?) = Unit
                })
            }
            append(provider, endpoint, 6)
            append(provider, action("验证并启用回传", enabled = !busy) { enableRelay() }, 8)
            if (libre != null) append(provider, action("停用回传", enabled = !busy && activeTurn == null) {
                libre = null
                editedEndpoint = ""
                getPreferences(MODE_PRIVATE).edit().remove("relay_endpoint").apply()
                showNotice("已改为手机端离线翻译。")
                refresh()
            }, 7)
            append(provider, caption(getString(R.string.google_translation_disclosure), 13f, muted), 12)
            append(provider, caption(getString(R.string.google_translation_warranty), 13f, muted), 6)
        }
        append(content, provider, 14)
    }

    private fun enableRelay() {
        val candidate = runCatching { LibreTranslation(editedEndpoint.trim()) }.getOrElse {
            showNotice("请输入有效的 HTTPS 翻译服务地址。")
            return
        }
        runStandalone("正在验证翻译服务…") {
            try {
                if (!candidate.supportsPair(pair)) {
                    showNotice("服务暂不支持这个语对的两个方向。")
                    return@runStandalone
                }
                libre = candidate
                editedEndpoint = candidate.normalizedBaseUrl
                getPreferences(MODE_PRIVATE).edit().putString("relay_endpoint", editedEndpoint).apply()
                showNotice("已启用回传。翻译时会将原文发送到该服务。")
            } catch (error: LibreTranslationException) {
                showNotice(error.message ?: "无法连接翻译服务。")
            }
        }
    }

    private fun addNotice() {
        noticeView = caption(notice, 15f, muted).apply {
            importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_YES
            accessibilityLiveRegion = View.ACCESSIBILITY_LIVE_REGION_POLITE
            visibility = if (notice.isBlank()) View.GONE else View.VISIBLE
        }.also { append(content, it, 9) }
    }

    private fun showNotice(value: String) {
        notice = value
        noticeView?.apply {
            text = value
            visibility = if (value.isBlank()) View.GONE else View.VISIBLE
        }
    }

    private fun runStandalone(initial: String, block: suspend () -> Unit) {
        if (busy || activeTurn != null) {
            showNotice("请等待当前会话结束。")
            return
        }
        work = scope.launch {
            busy = true
            showNotice(initial)
            try {
                block()
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (_: Exception) {
                showNotice("未能完成。请确认离线语言包已下载后重试。")
            } finally {
                busy = false
                refresh()
            }
        }
    }

    private fun prepareModels() {
        val language = pair
        runStandalone("通过 Wi-Fi 准备离线语言包…") {
            translation.prepare(language)
            showNotice("${language.title}和中文的语言包已就绪。")
        }
    }

    private fun translateInput(source: BleLanguage, target: BleLanguage) {
        val value = input.trim()
        if (value.isEmpty()) {
            showNotice("请输入原文。")
            inputView?.requestFocus()
            return
        }
        runStandalone("正在翻译…") {
            val translated = translation.translate(value, source, target)
            check(translated.isNotBlank())
            original = ""
            result = translated
            googleResult = true
            resultLanguage = "${target.title}译文"
            showNotice("")
        }
    }

    private fun hasPermission(permission: String) = checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED

    private fun scan() {
        val missing = arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
            .filterNot(::hasPermission)
        if (missing.isEmpty()) bluetooth.startScan() else requestPermissions(missing.toTypedArray(), BLUETOOTH_PERMISSION)
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == BLUETOOTH_PERMISSION && grantResults.isNotEmpty() &&
            grantResults.all { it == PackageManager.PERMISSION_GRANTED }) {
            bluetooth.startScan()
        } else if (requestCode == BLUETOOTH_PERMISSION) {
            showNotice("请在系统设置中授予附近设备权限。")
        } else if (requestCode == AUDIO_PERMISSION) {
            showNotice(if (hasPermission(Manifest.permission.RECORD_AUDIO)) "设备语音处理已启用。" else "设备录音的识别需要系统语音权限。")
            refresh()
        }
    }

    override fun onState(state: BleState, message: String?) {
        this.state = state
        bluetoothMessage = message ?: ""
        if (page == Page.DEVICE) refresh()
    }

    override fun onDevices(devices: List<BleDevice>) {
        this.devices = devices
        if (page == Page.DEVICE) refresh()
    }

    override fun onTurn(turn: BleTurn) {
        work?.cancel()
        activeTurn = turn
        showNotice(if (turn.isAutomatic) "挂件正在录音，结束后自动识别方向。" else "挂件正在录音。")
    }

    override fun onPcm(turn: BleTurn, pcm: ShortArray) {
        if (activeTurn != turn) return
        if (!hasPermission(Manifest.permission.RECORD_AUDIO)) {
            bluetooth.cancel(turn)
            showNotice("请前往设备页启用语音处理。")
            return
        }
        work = scope.launch {
            var subtitlesSent = false
            try {
                showNotice("正在识别挂件录音…")
                val (source, transcript) = if (turn.isAutomatic) speech.transcribeAutomatically(pcm, turn.target)
                    else turn.source to speech.transcribe(pcm, turn.source)
                val target = if (turn.isAutomatic && source == turn.target) BleLanguage.ZH else turn.target
                val relay = libre
                val translated = withTimeout(7_000L) {
                    if (relay == null) translation.translate(transcript, source, target)
                    else relay.translate(transcript, source, target)
                }
                check(translated.isNotBlank())
                if (activeTurn != turn) return@launch
                original = transcript
                result = translated
                resultLanguage = "${source.title} → ${target.title}"
                googleResult = relay == null
                if (relay == null) {
                    bluetooth.sendResult(turn, transcript, "请在手机查看译文", null)
                    showNotice("译文已显示在手机上。")
                    if (page == Page.TRANSLATE) refresh()
                    return@launch
                }
                bluetooth.sendText(turn, transcript, translated)
                subtitlesSent = true
                showNotice("正在准备挂件播报…")
                if (page == Page.TRANSLATE) refresh()
                val voice = withTimeout(9_000L) { speech.synthesize(translated, target) }
                if (activeTurn == turn) bluetooth.finishWithSpeech(turn, voice)
            } catch (timeout: kotlinx.coroutines.TimeoutCancellationException) {
                finishWithError(turn, subtitlesSent)
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (speechFailure: PhoneSpeechException) {
                finishWithError(turn, subtitlesSent, speechFailure.message)
            } catch (relayFailure: LibreTranslationException) {
                finishWithError(turn, subtitlesSent, relayFailure.message)
            } catch (_: Exception) {
                finishWithError(turn, subtitlesSent)
            }
        }
    }

    private fun finishWithError(turn: BleTurn, subtitlesSent: Boolean, detail: String? = null) {
        if (activeTurn != turn) return
        if (subtitlesSent) {
            bluetooth.finishWithSpeech(turn, null)
            showNotice("译文已发送，此句无法进行语音播报。")
        } else {
            bluetooth.cancel(turn)
            showNotice(detail ?: "未能完成识别或翻译。请确认语言包已准备好，再清楚说一句。")
        }
    }

    override fun onTurnEnded(turn: BleTurn, reason: String?) {
        if (activeTurn != turn) return
        activeTurn = null
        work?.cancel()
        if (reason != null) showNotice(reason)
        else if (notice == "正在准备挂件播报…") showNotice("")
    }

    private val BleLanguage.title: String
        get() = when (this) {
            BleLanguage.ZH -> "中文"
            BleLanguage.EN -> "英语"
            BleLanguage.JA -> "日语"
            BleLanguage.KO -> "韩语"
        }

    private val BleState.title: String
        get() = when (this) {
            BleState.DISCONNECTED -> "未连接"
            BleState.SCANNING -> "正在搜索附近挂件"
            BleState.CONNECTING -> "正在连接"
            BleState.PAIRING -> "请在两端核对六位数字"
            BleState.READY -> "挂件已连接"
            BleState.ERROR -> "连接未完成"
        }

    private companion object {
        val PAIRS = listOf(BleLanguage.EN, BleLanguage.JA, BleLanguage.KO)
        const val BLUETOOTH_PERMISSION = 10
        const val AUDIO_PERMISSION = 11
    }
}
