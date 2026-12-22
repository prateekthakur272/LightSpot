package io.github.prateekthakur272.lightspot.engine

import io.github.prateekthakur272.engine.OperationInfo

enum class ToolTab(val label: String) {
    AUTO("Auto"),
    LOOKS("Looks"),
    LIGHT("Light"),
    COLOR("Color"),
    EFFECTS("Effects"),
    DETAIL("Detail"),
    OPTICS("Optics"),
    CROP("Geometry"),
    RAW("RAW"),
}

object ToolCatalogMapper {
    private val lightOps = setOf("exposure", "tone", "brightness", "parametric-curve")
    private val colorOps = setOf("white-balance", "color", "hsl", "color-grading", "calibration", "black-white", "channel-mixer")
    private val detailOps = setOf("detail", "sharpen", "denoise", "denoise-nlm", "deblur", "soften-skin")
    private val opticsOps = setOf("lens-correction")
    private val geometryOps = setOf("orientation", "crop", "straighten", "perspective", "expand")
    private val rawOps = setOf("raw-develop")
    private val hiddenInGenericSliders = setOf("local", "lut", "overlay", "heal", "red-eye", "curve")

    private val effectsOps = setOf(
        "dehaze", "clarity", "texture", "structure", "ambiance", "vignette", "grain", "halation",
        "glamour-glow", "tonal-contrast", "hdr-scape", "drama", "grunge", "grainy-film",
        "vintage", "retrolux", "noir", "lens-blur", "frame",
    )

    fun tabForOperation(op: OperationInfo): ToolTab? {
        if (op.type in hiddenInGenericSliders) return null
        return when (op.type) {
            in rawOps -> ToolTab.RAW
            in lightOps -> ToolTab.LIGHT
            in colorOps -> ToolTab.COLOR
            in detailOps -> ToolTab.DETAIL
            in opticsOps -> ToolTab.OPTICS
            in geometryOps -> ToolTab.CROP
            in effectsOps -> ToolTab.EFFECTS
            else -> when (op.category.lowercase()) {
                "light", "tone" -> ToolTab.LIGHT
                "color", "colour" -> ToolTab.COLOR
                "detail" -> ToolTab.DETAIL
                "geometry", "transform" -> ToolTab.CROP
                "optics", "lens" -> ToolTab.OPTICS
                "raw" -> ToolTab.RAW
                else -> ToolTab.EFFECTS
            }
        }
    }

    fun groupByTab(ops: List<OperationInfo>): Map<ToolTab, List<OperationInfo>> {
        val grouped = linkedMapOf<ToolTab, MutableList<OperationInfo>>()
        for (op in ops) {
            val tab = tabForOperation(op) ?: continue
            grouped.getOrPut(tab) { mutableListOf() }.add(op)
        }
        return grouped
    }
}
