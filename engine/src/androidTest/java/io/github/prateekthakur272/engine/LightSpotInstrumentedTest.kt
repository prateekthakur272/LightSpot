package io.github.prateekthakur272.engine

import android.graphics.Bitmap
import android.graphics.Color
import android.util.Log
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONArray
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import java.io.ByteArrayOutputStream
import java.io.File

/** Runs the real native engine through JNI on a device: the host C++ tests cannot reach this layer. */
@RunWith(AndroidJUnit4::class)
class LightSpotInstrumentedTest {
    private val tag = "LightSpotTest"
    private lateinit var engine: LightSpotEngine
    private lateinit var dir: File
    private val toClose = mutableListOf<AutoCloseable>()

    private fun <T : AutoCloseable> T.track(): T = also { toClose += it }

    @Before
    fun setUp() {
        engine = LightSpotEngine().track()
        dir = File(InstrumentationRegistry.getInstrumentation().targetContext.cacheDir, "lightspot").apply { mkdirs() }
    }

    @After
    fun tearDown() {
        toClose.reversed().forEach { it.close() }
        dir.deleteRecursively()
    }

    private fun photo(w: Int = 640, h: Int = 480): Bitmap {
        val bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
        val px = IntArray(w * h) { i ->
            val x = i % w
            val y = i / w
            val block = if ((x / 40 + y / 40) % 2 == 0) 60 else 0
            Color.rgb((x * 255 / w + block).coerceAtMost(255), y * 255 / h, 180 - x * 120 / w)
        }
        bmp.setPixels(px, 0, w, 0, 0, w, h)
        return bmp
    }

    private fun encoded(bmp: Bitmap, format: Bitmap.CompressFormat): ByteArray =
        ByteArrayOutputStream().also { bmp.compress(format, 95, it) }.toByteArray()

    private fun doc(vararg ops: Pair<String, String>): String {
        val arr = JSONArray()
        ops.forEachIndexed { i, (type, params) ->
            arr.put(JSONObject().put("id", "op$i").put("type", type).put("parameters", JSONObject(params)))
        }
        return JSONObject().put("schemaVersion", 1).put("operations", arr).toString()
    }

    @Test
    fun buildInfoReportsCodecsAndBackends() {
        val info = JSONObject(LightSpotEngine.buildInfo)
        Log.i(tag, "buildInfo=$info")
        assertTrue("PNG codec", info.getBoolean("png"))
        assertTrue("JPEG codec", info.getBoolean("jpeg"))
        assertTrue("RAW", info.getBoolean("raw"))
        assertTrue("OpenCV linked", info.getBoolean("opencv"))
        assertTrue(info.getString("opencvVersion").startsWith("4."))
        assertTrue("Vulkan compiled", info.getBoolean("vulkanCompiled"))
        assertEquals(64, info.getInt("pointerBits"))
    }

    @Test
    fun decodesPngAndJpegAndRendersToABitmap() {
        for (format in listOf(Bitmap.CompressFormat.PNG, Bitmap.CompressFormat.JPEG)) {
            val src = LightSpotImage.decode(encoded(photo(), format)).track()
            assertEquals(640, src.width)
            assertEquals(480, src.height)
            val result = engine.render(src, doc("exposure" to """{"ev":1}""", "vignette" to """{"amount":-40}"""), maxDimension = 320)
            val out = result.image.track()
            assertEquals(320, out.width)
            assertEquals(240, out.height)
            assertTrue(result.warnings.isEmpty())
            val bmp = out.toBitmap()
            // One stop brighter than the source in the middle of the frame.
            val mid = Color.green(bmp.getPixel(160, 120))
            val orig = Color.green(photo().getPixel(320, 240))
            assertTrue("$format: exposure should brighten ($orig -> $mid)", mid > orig)
            assertEquals(255, Color.alpha(bmp.getPixel(5, 5)))
        }
    }

    @Test
    fun everyOperationAndLookRendersWithoutError() {
        val src = LightSpotImage.decode(encoded(photo(320, 240), Bitmap.CompressFormat.PNG)).track()
        val ops = JSONArray(LightSpotCatalog.operationsJson())
        assertTrue(ops.length() > 30)
        var rendered = 0
        for (i in 0 until ops.length()) {
            val o = ops.getJSONObject(i)
            if (o.getBoolean("source")) continue
            val type = o.getString("type")
            val params = when (type) {  // strong settings so the operation actually does something
                "heal" -> """{"spots":[{"x":0.5,"y":0.5,"radius":0.05}]}"""
                "expand" -> """{"left":0.1,"fill":"mirror"}"""
                "perspective" -> """{"vertical":30}"""
                "frame" -> """{"width":6}"""
                "lens-blur" -> """{"strength":60}"""
                "glamour-glow" -> """{"glow":60}"""
                "hdr-scape" -> """{"strength":60}"""
                "drama" -> """{"amount":60}"""
                "grunge" -> """{"texture":60}"""
                "vintage" -> """{"fade":40,"vignette":40}"""
                "retrolux" -> """{"leak":60}"""
                "local" -> """{"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.3,"ry":0.2}],"operations":[{"type":"exposure","parameters":{"ev":1}}]}"""
                "color-grading" -> """{"shadowsHue":200,"shadowsSat":50,"highlightsHue":35,"highlightsSat":50,"globalSat":10}"""
                "calibration" -> """{"redHue":30,"blueSat":40,"shadowsTint":20}"""
                "dehaze" -> """{"amount":60}"""
                "lens-correction" -> """{"distortion":30,"caRed":20,"vignette":30,"defringePurple":50}"""
                "detail" -> """{"amount":80,"radius":1.2,"detail":40,"masking":30}"""
                "texture" -> """{"amount":50}"""
                "parametric-curve" -> """{"shadows":40,"highlights":-30}"""
                "lut", "overlay" -> continue  // need assets, covered below
                else -> o.getJSONObject("defaults").toString()
            }
            engine.render(src, doc(type to params), maxDimension = 160).image.close()
            rendered++
        }
        Log.i(tag, "rendered $rendered operations")
        assertTrue(rendered > 33)

        val looks = JSONArray(LightSpotCatalog.looksJson())
        assertTrue(looks.length() >= 12)
        for (i in 0 until looks.length()) {
            val merged = LightSpotCatalog.applyPreset(doc(), looks.getJSONObject(i).toString(), 0.7f)
            engine.render(src, merged, maxDimension = 160).image.close()
        }
    }

    @Test
    fun exportsJpegAndPngFilesAtFullAndReducedSize() {
        val src = LightSpotImage.decode(encoded(photo(), Bitmap.CompressFormat.JPEG)).track()
        val edit = doc("crop" to """{"x":0,"y":0,"width":0.5,"height":1}""", "sharpen" to """{"amount":60}""")
        var last = 0f
        for ((format, ext) in listOf(ImageFormat.JPEG to "jpg", ImageFormat.PNG to "png")) {
            val file = File(dir, "full.$ext")
            val (w, h) = engine.export(src, edit, file.path, format, progress = { last = it })
            assertEquals(320, w)
            assertEquals(480, h)
            assertEquals(1f, last, 1e-6f)
            assertTrue(file.length() > 1000)
            val bmp = android.graphics.BitmapFactory.decodeFile(file.path)
            assertNotNull("platform decoder must accept our $ext", bmp)
            assertEquals(320, bmp.width)

            val small = File(dir, "small.$ext")
            val (sw, sh) = engine.export(src, edit, small.path, format, maxDimension = 200)
            assertEquals(200, maxOf(sw, sh))
            assertEquals(sw, android.graphics.BitmapFactory.decodeFile(small.path).width)
        }
    }

    @Test
    fun regionRenderMatchesTheFullRender() {
        val src = LightSpotImage.decode(encoded(photo(), Bitmap.CompressFormat.PNG)).track()
        val edit = doc("clarity" to """{"amount":50}""", "vignette" to """{"amount":-30}""")
        assertEquals(640 to 480, engine.outputSize(src, edit))
        val full = engine.render(src, edit).image.track().toBitmap()
        val region = engine.renderRegion(src, edit, 100, 60, 120, 80).track().toBitmap()
        assertEquals(120, region.width)
        var worst = 0
        for (y in 0 until 80 step 7) for (x in 0 until 120 step 5) {
            val a = full.getPixel(100 + x, 60 + y)
            val b = region.getPixel(x, y)
            worst = maxOf(worst, Math.abs(Color.red(a) - Color.red(b)), Math.abs(Color.green(a) - Color.green(b)))
        }
        assertTrue("region differs from the full render by $worst", worst <= 1)
    }

    @Test
    fun lutAndOverlayAssets() {
        val src = LightSpotImage.decode(encoded(photo(200, 150), Bitmap.CompressFormat.PNG)).track()
        val cube = buildString {
            append("LUT_3D_SIZE 2\n")
            for (b in 0..1) for (g in 0..1) for (r in 0..1) append("${1 - r} ${1 - g} ${1 - b}\n")  // invert
        }
        val lutId = LightSpotAssets.putLut(cube)
        assertEquals(lutId, LightSpotAssets.putLut(cube))
        val inverted = engine.render(src, doc("lut" to """{"asset":"$lutId"}""")).image.track().toBitmap()
        val orig = photo(200, 150).getPixel(100, 75)
        assertEquals((255 - Color.red(orig)).toDouble(), Color.red(inverted.getPixel(100, 75)).toDouble(), 3.0)

        val texture = LightSpotImage.decode(encoded(photo(64, 64), Bitmap.CompressFormat.PNG)).track()
        val imgId = LightSpotAssets.putImage(texture)
        val blended = engine.render(src, doc("overlay" to """{"asset":"$imgId","blend":"multiply","opacity":80}"""))
        blended.image.close()
        assertTrue(LightSpotAssets.remove(lutId))
        assertTrue(LightSpotAssets.remove(imgId))
        engine.clearCache()  // an unchanged node is otherwise served from the render cache
        try {
            engine.render(src, doc("lut" to """{"asset":"$lutId"}"""))
            fail("a removed asset must not render")
        } catch (e: LightSpotException) {
            assertEquals(LightSpotException.Status.NOT_FOUND, e.status)
        }
    }

    @Test
    fun errorsAreExceptionsAndCancellationWorks() {
        try {
            LightSpotImage.decode(byteArrayOf(1, 2, 3, 4))
            fail("garbage must not decode")
        } catch (e: LightSpotException) {
            assertEquals(LightSpotException.Status.UNSUPPORTED_FORMAT, e.status)
        }
        val src = LightSpotImage.decode(encoded(photo(64, 64), Bitmap.CompressFormat.PNG)).track()
        try {
            engine.render(src, "{not json")
            fail()
        } catch (e: LightSpotException) {
            assertEquals(LightSpotException.Status.PARSE, e.status)
        }
        CancelToken().use { token ->
            token.cancel()
            try {
                engine.render(src, doc(), cancel = token)
                fail()
            } catch (e: LightSpotException) {
                assertTrue(e.isCancelled)
            }
        }
        val closed = LightSpotImage.decode(encoded(photo(8, 8), Bitmap.CompressFormat.PNG))
        closed.close()
        closed.close()  // idempotent
        try { closed.width; fail() } catch (_: IllegalStateException) {}
    }

    @Test
    fun timesTypicalPreviewAndExport() {
        val src = LightSpotImage.decode(encoded(photo(4000, 3000), Bitmap.CompressFormat.JPEG)).track()
        val edit = doc(
            "tone" to """{"contrast":20,"shadows":30}""", "clarity" to """{"amount":40}""",
            "sharpen" to """{"amount":50}""", "vignette" to """{"amount":-30}""",
        )
        fun ms(block: () -> Unit): Long { val t = System.nanoTime(); block(); return (System.nanoTime() - t) / 1_000_000 }
        val cold = ms { engine.render(src, edit, maxDimension = 1600).image.close() }
        val warm = ms { engine.render(src, edit, maxDimension = 1600).image.close() }
        val file = File(dir, "big.jpg")
        val export = ms { engine.export(src, edit, file.path, ImageFormat.JPEG) }
        Log.i(tag, "12MP: cold preview ${cold}ms, cached preview ${warm}ms, full export ${export}ms (${file.length() / 1024} KB)")
        assertTrue(warm <= cold)
        assertTrue(file.length() > 100_000)
    }

    @Test
    fun displayP3ExportEmbedsAProfileTheSystemUnderstands() {
        val src = LightSpotImage.decode(encoded(photo(), Bitmap.CompressFormat.PNG)).track()
        for ((format, ext) in listOf(ImageFormat.JPEG to "jpg", ImageFormat.PNG to "png")) {
            val file = File(dir, "p3.$ext")
            engine.export(src, doc(), file.path, format, displayP3 = true)
            val bmp = android.graphics.BitmapFactory.decodeFile(file.path)
            assertNotNull(bmp)
            val name = bmp.colorSpace?.name
            Log.i(tag, "$ext decodes as colour space $name")
            assertEquals("Display P3", name)   // Android parsed our generated ICC profile
            val plain = File(dir, "srgb.$ext")
            engine.export(src, doc(), plain.path, format)
            assertTrue(android.graphics.BitmapFactory.decodeFile(plain.path).colorSpace?.name?.contains("sRGB") == true)
        }
    }

    @Test
    fun autoEnhanceAndHorizon() {
        val dark = Bitmap.createBitmap(300, 200, Bitmap.Config.ARGB_8888).also { b ->
            for (y in 0 until 200) for (x in 0 until 300) b.setPixel(x, y, Color.rgb(8 + x / 12, 6 + y / 14, 10))
        }
        val src = LightSpotImage.decode(encoded(dark, Bitmap.CompressFormat.PNG)).track()
        val preset = src.autoEnhanceJson()
        val ops = JSONObject(preset).getJSONArray("operations")
        assertTrue("a dark picture should get suggestions", ops.length() > 0)
        val ev = (0 until ops.length()).map { ops.getJSONObject(it) }.firstOrNull { it.getString("type") == "exposure" }
        assertTrue(ev != null && ev.getJSONObject("parameters").getDouble("ev") > 0.3)
        val merged = LightSpotCatalog.applyPreset(doc(), preset, 1f)
        val out = engine.render(src, merged).image.track().toBitmap()
        assertTrue(Color.green(out.getPixel(150, 100)) > Color.green(dark.getPixel(150, 100)))

        // A tilted scene: rotate a block pattern by 6 degrees with the platform canvas and ask for the angle.
        val level = Bitmap.createBitmap(480, 320, Bitmap.Config.ARGB_8888)
        val c = android.graphics.Canvas(level)
        c.drawColor(Color.rgb(40, 40, 50))
        val paint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(220, 220, 210) }
        c.rotate(6f, 240f, 160f)
        for (i in -3..8) c.drawRect(i * 90f, 20f, i * 90f + 50f, 150f, paint)
        c.drawRect(-200f, 200f, 700f, 330f, android.graphics.Paint().apply { color = Color.rgb(90, 130, 80) })
        val tilted = LightSpotImage.decode(encoded(level, Bitmap.CompressFormat.PNG)).track()
        val h = tilted.detectHorizon()
        Log.i(tag, "horizon: ${h?.angleDegrees} conf=${h?.confidence}")
        assertNotNull(h)
        assertEquals(-6.0, h!!.angleDegrees.toDouble(), 1.0)
    }

    @Test
    fun exifTravelsFromJpegSourceToExport() {
        val tmp = File(dir, "in.jpg").apply { writeBytes(encoded(photo(), Bitmap.CompressFormat.JPEG)) }
        android.media.ExifInterface(tmp.path).apply {
            setAttribute(android.media.ExifInterface.TAG_MAKE, "ACME")
            setAttribute(android.media.ExifInterface.TAG_MODEL, "Test Camera")
            setAttribute(android.media.ExifInterface.TAG_ORIENTATION, "6")
            setAttribute(android.media.ExifInterface.TAG_GPS_LATITUDE, "10/1,20/1,30/1")
            setAttribute(android.media.ExifInterface.TAG_GPS_LATITUDE_REF, "N")
            setAttribute(android.media.ExifInterface.TAG_GPS_LONGITUDE, "20/1,10/1,5/1")
            setAttribute(android.media.ExifInterface.TAG_GPS_LONGITUDE_REF, "E")
            saveAttributes()
        }
        val src = LightSpotImage.decode(tmp.readBytes()).track()
        val keep = File(dir, "keep.jpg")
        engine.export(src, doc(), keep.path, ImageFormat.JPEG)
        var e = android.media.ExifInterface(keep.path)
        assertEquals("ACME", e.getAttribute(android.media.ExifInterface.TAG_MAKE))
        assertEquals(1, e.getAttributeInt(android.media.ExifInterface.TAG_ORIENTATION, 0))  // pixels are already upright
        assertTrue("GPS must be kept by default", e.getLatLong(FloatArray(2)))
        assertEquals(480, android.graphics.BitmapFactory.decodeFile(keep.path).width)       // 640x480, orientation 6 -> 480 wide

        val noLoc = File(dir, "noloc.jpg")
        engine.export(src, doc(), noLoc.path, ImageFormat.JPEG, stripLocation = true)
        e = android.media.ExifInterface(noLoc.path)
        assertEquals("ACME", e.getAttribute(android.media.ExifInterface.TAG_MAKE))
        assertFalse("GPS must be gone", e.getLatLong(FloatArray(2)))

        val none = File(dir, "none.jpg")
        engine.export(src, doc(), none.path, ImageFormat.JPEG, keepMetadata = false)
        assertEquals(null, android.media.ExifInterface(none.path).getAttribute(android.media.ExifInterface.TAG_MAKE))
    }

    @Test
    fun embeddedAdobeRgbProfileMatchesAndroidsOwnColourManagement() {
        val w = 64
        val h = 64
        val adobe = android.graphics.ColorSpace.get(android.graphics.ColorSpace.Named.ADOBE_RGB)
        val src = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888, true, adobe)
        val colours = listOf(Color.rgb(200, 100, 50), Color.rgb(60, 140, 90), Color.rgb(90, 90, 200), Color.rgb(128, 128, 128))
        for (y in 0 until h) for (x in 0 until w) src.setPixel(x, y, colours[(x / 32) + 2 * (y / 32)])
        val jpeg = ByteArrayOutputStream().also { src.compress(Bitmap.CompressFormat.JPEG, 100, it) }.toByteArray()

        // Android's answer: decode (keeps Adobe RGB) and draw into an sRGB bitmap, which converts.
        val decoded = android.graphics.BitmapFactory.decodeByteArray(jpeg, 0, jpeg.size)
        assertEquals("Adobe RGB (1998)", decoded.colorSpace?.name)
        val reference = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
        android.graphics.Canvas(reference).drawBitmap(decoded, 0f, 0f, null)

        val ours = engine.render(LightSpotImage.decode(jpeg).track(), doc()).image.track().toBitmap()
        var worst = 0
        for ((px, py) in listOf(16 to 16, 48 to 16, 16 to 48, 48 to 48)) {
            val a = reference.getPixel(px, py)
            val b = ours.getPixel(px, py)
            val d = maxOf(Math.abs(Color.red(a) - Color.red(b)), Math.abs(Color.green(a) - Color.green(b)), Math.abs(Color.blue(a) - Color.blue(b)))
            Log.i(tag, "adobe ($px,$py): android=${Integer.toHexString(a)} ours=${Integer.toHexString(b)} diff=$d")
            worst = maxOf(worst, d)
        }
        assertTrue("our conversion differs from Android's by $worst", worst <= 6)
    }

    @Test
    fun exportsAWideImageInColumnsWithinAMemoryBudget() {
        val bmp = photo(6000, 700)
        val src = LightSpotImage.decode(encoded(bmp, Bitmap.CompressFormat.JPEG)).track()
        val edit = doc("clarity" to """{"amount":50}""", "glamour-glow" to """{"glow":40}""")
        val file = File(dir, "wide.png")
        val (w, h) = engine.export(src, edit, file.path, ImageFormat.PNG, memoryBudgetBytes = 48L shl 20)
        assertEquals(6000, w)
        assertEquals(700, h)
        // Same pixels as the whole-image render, checked on a window of the file.
        val exported = android.graphics.BitmapFactory.decodeFile(file.path)
        val region = engine.renderRegion(src, edit, 2500, 200, 200, 120).track().toBitmap()
        var worst = 0
        for (y in 0 until 120 step 9) for (x in 0 until 200 step 11) {
            val a = exported.getPixel(2500 + x, 200 + y)
            val b = region.getPixel(x, y)
            worst = maxOf(worst, Math.abs(Color.red(a) - Color.red(b)), Math.abs(Color.green(a) - Color.green(b)), Math.abs(Color.blue(a) - Color.blue(b)))
        }
        assertTrue("tiled export differs from the region render by $worst", worst <= 1)
    }

    private val gpuCases = listOf(
        "exposure" to """{"ev":1.2}""",
        "white-balance" to """{"temperature":4200,"tint":25}""",
        "tone" to """{"contrast":35,"shadows":40,"highlights":-30,"whites":20,"blacks":-15}""",
        "color" to """{"saturation":30,"vibrance":45}""",
        "curve" to """{"master":[[0,0],[0.4,0.3],[1,1]],"red":[[0,0],[1,0.9]],"blue":[[0,0.05],[1,1]]}""",
        "brightness" to """{"amount":45}""",
        "vignette" to """{"amount":-55,"midpoint":40,"feather":60,"roundness":30}""",
        "black-white" to """{"filter":"red","contrast":25,"brightness":10,"toning":30}""",
        "parametric-curve" to """{"shadows":45,"darks":-20,"lights":30,"highlights":-40,"midSplit":55}""",
    )

    private fun maxAndMeanDiff(a: Bitmap, b: Bitmap): Pair<Int, Double> {
        val pa = IntArray(a.width * a.height).also { a.getPixels(it, 0, a.width, 0, 0, a.width, a.height) }
        val pb = IntArray(b.width * b.height).also { b.getPixels(it, 0, b.width, 0, 0, b.width, b.height) }
        var worst = 0
        var sum = 0L
        for (i in pa.indices) {
            val d = maxOf(Math.abs(Color.red(pa[i]) - Color.red(pb[i])), Math.abs(Color.green(pa[i]) - Color.green(pb[i])), Math.abs(Color.blue(pa[i]) - Color.blue(pb[i])))
            worst = maxOf(worst, d)
            sum += d
        }
        return worst to sum.toDouble() / pa.size
    }

    @Test
    fun gpuResultsMatchTheCpuForEveryKernel() {
        assertTrue("this device has no usable Vulkan compute", LightSpotEngine.gpuAvailable)
        Log.i(tag, "GPU: ${LightSpotEngine.gpuDeviceName}")
        val src = LightSpotImage.decode(encoded(photo(1200, 800), Bitmap.CompressFormat.PNG)).track()
        for ((type, params) in gpuCases) {
            val edit = doc(type to params)
            val cpu = engine.render(src, edit, useCache = false)
            val gpu = engine.render(src, edit, useCache = false, gpu = GpuMode.ALWAYS)
            assertEquals("$type should run on the GPU", 1, gpu.gpuOperations)
            assertEquals(0, cpu.gpuOperations)
            assertTrue("$type: ${gpu.warnings}", gpu.warnings.isEmpty())
            val (worst, mean) = maxAndMeanDiff(cpu.image.track().toBitmap(), gpu.image.track().toBitmap())
            Log.i(tag, "gpu vs cpu $type: max diff $worst levels, mean $mean")
            assertTrue("$type differs by $worst levels", worst <= 2)
            assertTrue("$type mean diff $mean", mean < 0.25)
        }
        // All eight in one chain: a single upload and download.
        val all = doc(*gpuCases.toTypedArray())
        val cpu = engine.render(src, all, useCache = false)
        val gpu = engine.render(src, all, useCache = false, gpu = GpuMode.ALWAYS)
        assertEquals(gpuCases.size, gpu.gpuOperations)
        val (worst, mean) = maxAndMeanDiff(cpu.image.track().toBitmap(), gpu.image.track().toBitmap())
        Log.i(tag, "gpu vs cpu, chain of ${gpuCases.size}: max diff $worst levels, mean $mean")
        assertTrue("chain differs by $worst levels", worst <= 4)
        assertTrue(mean < 0.5)
    }

    @Test
    fun gpuRunsAreSplitAroundOperationsWithoutAKernel() {
        assertTrue(LightSpotEngine.gpuAvailable)
        val src = LightSpotImage.decode(encoded(photo(400, 300), Bitmap.CompressFormat.PNG)).track()
        val edit = doc("exposure" to """{"ev":0.5}""", "color" to """{"saturation":20}""", "clarity" to """{"amount":40}""", "brightness" to """{"amount":20}""")
        val r = engine.render(src, edit, useCache = false, gpu = GpuMode.ALWAYS)
        assertEquals(4, r.executedOperations)
        assertEquals(3, r.gpuOperations)                                   // [exposure, color] and [brightness]; clarity on the CPU
        val strict = engine.render(src, edit, useCache = false, gpu = GpuMode.AUTO)
        assertEquals(0, strict.gpuOperations)                              // AUTO: these runs are too cheap to pay for the transfer
        val cpu = engine.render(src, edit, useCache = false)
        val (worst, _) = maxAndMeanDiff(cpu.image.track().toBitmap(), r.image.track().toBitmap())
        assertTrue("mixed CPU/GPU result differs by $worst", worst <= 3)
        r.image.close(); strict.image.close(); cpu.image.close()
    }

    @Test
    fun autoModeUsesTheGpuOnlyWhereItPaysOff() {
        assertTrue(LightSpotEngine.gpuAvailable)
        val src = LightSpotImage.decode(encoded(photo(600, 400), Bitmap.CompressFormat.PNG)).track()
        fun gpuOps(vararg ops: Pair<String, String>, mode: GpuMode = GpuMode.AUTO) =
            engine.render(src, doc(*ops), useCache = false, gpu = mode).also { it.image.close() }.gpuOperations
        // Two multiplies are cheaper on the CPU than moving the image.
        assertEquals(0, gpuOps("exposure" to """{"ev":0.5}""", "white-balance" to """{"temperature":5000}"""))
        // Heavy per-pixel work is worth the trip, as one run of three.
        assertEquals(3, gpuOps("tone" to """{"contrast":30}""", "color" to """{"saturation":20}""", "curve" to """{"master":[[0,0],[0.5,0.6],[1,1]]}"""))
        // Off never touches the GPU, Always does even for a single cheap operation.
        assertEquals(0, gpuOps("tone" to """{"contrast":30}""", "color" to """{"saturation":20}""", mode = GpuMode.OFF))
        assertEquals(1, gpuOps("exposure" to """{"ev":0.5}""", mode = GpuMode.ALWAYS))
    }

    @Test
    fun gpuTimingAgainstTheCpu() {
        assertTrue(LightSpotEngine.gpuAvailable)
        val src = LightSpotImage.decode(encoded(photo(4000, 3000), Bitmap.CompressFormat.JPEG)).track()
        // The render cache is keyed by the edit, not by the backend, so each backend gets its own exposure values:
        // otherwise the second one would be served the first one's results.
        fun edit(n: Int, i: Int, gpu: Boolean) =
            doc(*(listOf("exposure" to """{"ev":${0.1 + i * 0.01 + if (gpu) 0.5 else 0.0}}""") + gpuCases.drop(1)).take(n).toTypedArray())
        fun median(n: Int, maxDim: Int, gpu: Boolean): Long {
            engine.render(src, edit(n, 0, gpu), maxDimension = maxDim, gpu = if (gpu) GpuMode.ALWAYS else GpuMode.OFF).image.close()   // warm up: decode, pipeline creation
            val times = (1..9).map { i ->
                val t = System.nanoTime()
                val r = engine.render(src, edit(n, i, gpu), maxDimension = maxDim, gpu = if (gpu) GpuMode.ALWAYS else GpuMode.OFF)
                assertEquals(if (gpu) n else 0, r.gpuOperations)
                assertEquals(n, r.executedOperations)   // nothing came from the cache
                r.image.close()
                (System.nanoTime() - t) / 1_000_000
            }.sorted()
            return times[times.size / 2]
        }
        engine.clearCache()
        for (dim in listOf(1280, 2400)) for (n in listOf(1, 2, 4, 8)) {
            val cpu = median(n, dim, false)
            engine.clearCache()
            val gpu = median(n, dim, true)
            engine.clearCache()
            Log.i(tag, "$n per-pixel operation(s) at $dim px: CPU ${cpu}ms, GPU ${gpu}ms")
        }
    }

    @Test
    fun lightroomToolsRenderAndAutoAdjustHonoursItsOptions() {
        // A hazy, warm picture: a contrasty scene veiled by a bright cool haze, lit by orange light.
        val w = 480
        val h = 320
        val hazy = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
        val px = IntArray(w * h) { i ->
            val x = i % w
            val y = i / w
            val block = if ((x / 40 + y / 40) % 2 == 0) 1.0f else 0.35f
            val sky = y < 90
            val r = if (sky) 0.35f else 0.55f * block
            val g = if (sky) 0.5f else 0.40f * block
            val b = if (sky) 0.8f else 0.22f * block
            fun veil(c: Float, a: Float) = (c * 0.55f + a * 0.45f).coerceIn(0f, 1f)
            Color.rgb((veil(r, 0.85f) * 255).toInt(), (veil(g, 0.85f) * 255).toInt(), (veil(b, 0.88f) * 255).toInt())
        }
        hazy.setPixels(px, 0, w, 0, 0, w, h)
        val src = LightSpotImage.decode(encoded(hazy, Bitmap.CompressFormat.PNG)).track()

        fun types(json: String) = JSONObject(json).getJSONArray("operations").let { a -> (0 until a.length()).map { a.getJSONObject(it).getString("type") } }
        val all = types(src.autoEnhanceJson())
        Log.i(tag, "auto proposes: $all")
        assertTrue("a veiled picture should get dehaze: $all", "dehaze" in all)
        assertEquals(listOf("dehaze"), types(src.autoEnhanceJson(setOf(AutoAdjust.DEHAZE))))
        assertTrue(types(src.autoEnhanceJson(emptySet())).isEmpty())
        assertTrue("dehaze" !in types(src.autoEnhanceJson(setOf(AutoAdjust.TONE, AutoAdjust.COLOR))))

        // Dehaze really restores contrast: the spread of luma grows.
        fun spread(b: Bitmap): Double {
            var s = 0.0
            var s2 = 0.0
            var n = 0
            for (y in 0 until b.height step 3) for (x in 0 until b.width step 3) {
                val p = b.getPixel(x, y)
                val l = 0.2126 * Color.red(p) + 0.7152 * Color.green(p) + 0.0722 * Color.blue(p)
                s += l; s2 += l * l; n++
            }
            return Math.sqrt(s2 / n - (s / n) * (s / n))
        }
        val dehazed = engine.render(src, doc("dehaze" to """{"amount":80}""")).image.track().toBitmap()
        assertTrue("dehaze should add contrast: ${spread(hazy)} -> ${spread(dehazed)}", spread(dehazed) > spread(hazy) * 1.3)

        // The whole-image lens correction renders, and (being whole-image) the region path falls back to it.
        val lens = doc("lens-correction" to """{"distortion":40,"scale":110}""")
        assertEquals(480 to 320, engine.outputSize(src, lens))
        engine.renderRegion(src, lens, 100, 60, 120, 80).track()
        // Region render of a plane-based tool equals the full render.
        val edit = doc("dehaze" to """{"amount":50}""", "detail" to """{"amount":60,"masking":25}""", "color-grading" to """{"globalSat":30,"globalHue":30}""")
        val full = engine.render(src, edit).image.track().toBitmap()
        val region = engine.renderRegion(src, edit, 150, 90, 100, 80).track().toBitmap()
        var worst = 0
        for (y in 0 until 80 step 7) for (x in 0 until 100 step 9) {
            val a = full.getPixel(150 + x, 90 + y)
            val b = region.getPixel(x, y)
            worst = maxOf(worst, Math.abs(Color.red(a) - Color.red(b)), Math.abs(Color.green(a) - Color.green(b)), Math.abs(Color.blue(a) - Color.blue(b)))
        }
        assertTrue("region render differs from the full render by $worst", worst <= 1)
    }

    @Test
    fun cameraAndFilmLooksCoverTheBrandsAndRenderOnADevice() {
        val byBrand = LightSpotCatalog.looksByBrand()
        Log.i(tag, "looks by brand: " + byBrand.mapValues { it.value.size })
        for (brand in listOf("Kodak", "Fujifilm", "Nikon", "Hasselblad", "Canon", "Sony", "Leica", "Ilford", "Polaroid", "CineStill", "Lomography", "Agfa")) {
            assertTrue("missing brand $brand", byBrand[brand].orEmpty().isNotEmpty())
        }
        assertTrue(LightSpotCatalog.looks().size >= 100)
        assertTrue(LightSpotCatalog.looks().all { it.description.isNotEmpty() })
        val src = LightSpotImage.decode(encoded(photo(480, 320), Bitmap.CompressFormat.PNG)).track()
        fun chroma(b: Bitmap): Double {
            var s = 0.0; var n = 0
            for (y in 0 until b.height step 9) for (x in 0 until b.width step 9) {
                val p = b.getPixel(x, y)
                s += (maxOf(Color.red(p), Color.green(p), Color.blue(p)) - minOf(Color.red(p), Color.green(p), Color.blue(p))).toDouble(); n++
            }
            return s / n
        }
        var rendered = 0
        for (look in LightSpotCatalog.looks().filter { it.brand != "LightSpot" }) {
            val doc = LightSpotCatalog.applyPreset(doc(), look.json, 1f)
            val out = engine.render(src, doc, maxDimension = 240).image.track().toBitmap()
            if (look.monochrome && !look.json.contains("\"toning\":")) assertTrue("${look.brand} ${look.name} must be neutral", chroma(out) < 2.0)
            else if (!look.monochrome) assertTrue("${look.brand} ${look.name} lost its colour", chroma(out) > 8.0)
            rendered++
        }
        // A black-and-white look fades back to colour as its strength goes down.
        val tri = LightSpotCatalog.looks().first { it.brand == "Kodak" && it.name == "Tri-X 400" }
        val full = engine.render(src, LightSpotCatalog.applyPreset(doc(), tri.json, 1f), maxDimension = 240).image.track().toBitmap()
        val half = engine.render(src, LightSpotCatalog.applyPreset(doc(), tri.json, 0.5f), maxDimension = 240).image.track().toBitmap()
        val none = engine.render(src, LightSpotCatalog.applyPreset(doc(), tri.json, 0f), maxDimension = 240).image.track().toBitmap()
        assertTrue(chroma(full) < 2.0 && chroma(half) > chroma(full) + 3.0 && chroma(none) > chroma(half))
        Log.i(tag, "rendered $rendered camera looks")
    }

    @Test
    fun undoRedoMetadataMigrationAndMemoryTrimWork() {
        val ops = LightSpotCatalog.operations()
        val exposure = ops.first { it.type == "exposure" }.params.first()
        assertEquals(-5.0, exposure.min!!, 1e-9)
        assertEquals(5.0, exposure.max!!, 1e-9)
        assertTrue(ops.all { it.label.isNotEmpty() && it.category != "Other" })
        assertTrue(ops.first { it.type == "black-white" }.params.any { it.name == "filter" && it.choices!!.size == 6 })

        fun doc(ev: Double) = """{"schemaVersion":1,"operations":[{"id":"e1","type":"exposure","version":1,"enabled":true,"parameters":{"ev":$ev}}]}"""
        EditHistory(doc(0.0)).use { h ->
            assertFalse(h.canUndo)
            for (ev in listOf(0.1, 0.2, 0.3)) h.commit(doc(ev), "e1")   // one slider drag
            assertEquals(2, h.size)
            h.commit(doc(1.0))
            assertTrue(h.undo())
            assertTrue(h.current.contains("0.3"))
            assertTrue(h.redo())
            assertFalse(h.redo())
        }
        val m = LightSpotCatalog.migrate(doc(1.0))
        assertFalse(m.changed)   // already current

        val img = LightSpotImage.fromRgba8(ByteArray(64 * 64 * 4) { 120.toByte() }, 64, 64).track()
        engine.render(img, doc(1.0)).image.track()
        assertTrue(engine.cacheBytes > 0)
        engine.trimMemory(15)
        assertEquals(0L, engine.cacheBytes)
        engine.setCacheBudget(1L shl 20)
    }

    @Test
    fun advancedRetouchingFusionAndBlemishDetectionRunOnADevice() {
        fun photo(w: Int, h: Int, gain: Float): LightSpotImage {
            val px = ByteArray(w * h * 4)
            for (y in 0 until h) for (x in 0 until w) {
                val base = 0.002f + 1.2f * x / w
                val tex = 1f + 0.3f * (((x / 4) * 7 + (y / 4) * 13) % 5 - 2) / 2f
                val v = (minOf(1f, base * tex * gain).let { Math.pow(it.toDouble(), 1 / 2.2) } * 255).toInt().coerceIn(0, 255).toByte()
                val i = (y * w + x) * 4
                px[i] = v; px[i + 1] = v; px[i + 2] = v; px[i + 3] = 255.toByte()
            }
            return LightSpotImage.fromRgba8(px, w, h).track()
        }
        val bracket = listOf(photo(160, 120, 0.15f), photo(160, 120, 1f), photo(160, 120, 6f))
        val fused = LightSpotImage.fuseExposures(bracket).track()
        assertEquals(160, fused.width)
        assertEquals(120, fused.height)

        val ops = LightSpotCatalog.operations().map { it.type }
        for (t in listOf("denoise-nlm", "deblur", "soften-skin", "red-eye")) assertTrue(t, t in ops)
        val doc = """{"schemaVersion":1,"operations":[
            {"id":"n","type":"denoise-nlm","version":1,"enabled":true,"parameters":{"luminance":60,"color":40,"search":2}},
            {"id":"d","type":"deblur","version":1,"enabled":true,"parameters":{"amount":60,"radius":1.0,"iterations":4}},
            {"id":"s","type":"soften-skin","version":1,"enabled":true,"parameters":{"amount":60,"radius":10}},
            {"id":"r","type":"red-eye","version":1,"enabled":true,"parameters":{"spots":[{"x":0.5,"y":0.5,"radius":0.05}]}}]}"""
        val out = engine.render(fused, doc).image.track()
        assertEquals(160, out.width)
        // Spots can be found and healed through the API.
        val spots = LightSpotImage.fromRgba8(ByteArray(300 * 200 * 4) { if (it % 4 == 3) 255.toByte() else 150.toByte() }, 300, 200).track().detectBlemishesJson()
        assertEquals("[]", spots)
    }

    private fun peakRssMb(): Long =
        File("/proc/self/status").readLines().first { it.startsWith("VmHWM:") }.split(Regex("\\s+"))[1].toLong() / 1024

    private fun rssMb(): Long =
        File("/proc/self/status").readLines().first { it.startsWith("VmRSS:") }.split(Regex("\\s+"))[1].toLong() / 1024

    @Test
    fun aTwentyFourMegapixelExportWithHeavyFiltersStaysWithinItsMemoryBudget() {
        val w = 6000; val h = 4000
        val px = ByteArray(w * h * 4)
        for (y in 0 until h) for (x in 0 until w) {
            val i = (y * w + x) * 4
            val n = ((x * 7919 + y * 104729) % 23) - 11
            px[i] = (60 + 120 * x / w + n).coerceIn(0, 255).toByte()
            px[i + 1] = (50 + 130 * y / h + n).coerceIn(0, 255).toByte()
            px[i + 2] = (180 - 90 * x / w + n).coerceIn(0, 255).toByte()
            px[i + 3] = 255.toByte()
        }
        val src = LightSpotImage.fromRgba8(px, w, h).track()
        val doc = """{"schemaVersion":1,"operations":[
            {"id":"a","type":"exposure","version":1,"enabled":true,"parameters":{"ev":0.3}},
            {"id":"b","type":"clarity","version":1,"enabled":true,"parameters":{"amount":30}},
            {"id":"c","type":"denoise-nlm","version":1,"enabled":true,"parameters":{"luminance":40,"color":30,"search":1}},
            {"id":"d","type":"soften-skin","version":1,"enabled":true,"parameters":{"amount":40,"radius":15}},
            {"id":"e","type":"deblur","version":1,"enabled":true,"parameters":{"amount":40,"radius":0.8,"iterations":3}}]}"""
        val budget = 256L * 1024 * 1024
        val file = File(InstrumentationRegistry.getInstrumentation().targetContext.cacheDir, "big24mp.jpg")
        System.gc()
        val before = rssMb()
        val t0 = System.nanoTime()
        val (ow, oh) = engine.export(src, doc, file.path, ImageFormat.JPEG, memoryBudgetBytes = budget)
        val ms = (System.nanoTime() - t0) / 1_000_000
        val peak = peakRssMb()
        Log.i(tag, "24 MP export with heavy filters: ${ms} ms, rss before ${before} MB, peak ${peak} MB, budget ${budget shr 20} MB, file ${file.length() shr 10} KB")
        assertEquals(w, ow); assertEquals(h, oh)
        assertTrue(file.length() > 100_000)
        file.delete()
        // Pressure handling: after the export the render cache is dropped on request and later renders still work.
        engine.render(LightSpotImage.fromRgba8(ByteArray(200 * 200 * 4) { 100 }, 200, 200).track(), doc).image.track()
        engine.trimMemory(80)
        assertEquals(0L, engine.cacheBytes)
        // Memory grew by about the budget (a little slack for allocator overhead), not by the many 384 MB buffers that whole-image
        // float processing of 24 MP would need.
        val growth = peak - before
        assertTrue("memory grew by $growth MB with a ${budget shr 20} MB budget", growth <= (budget shr 20) * 13 / 10)
    }
}
