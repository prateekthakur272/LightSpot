package io.github.prateekthakur272.engine

/** Thrown when the native engine reports an error. [status] is one of the `Status` codes. */
class LightSpotException(val status: Int, message: String) : RuntimeException(message) {
    object Status {
        const val INVALID_ARGUMENT = 1
        const val UNSUPPORTED_FORMAT = 2
        const val DECODE_FAILED = 3
        const val ENCODE_FAILED = 4
        const val IO = 5
        const val OUT_OF_MEMORY = 6
        const val CANCELLED = 7
        const val NOT_FOUND = 8
        const val PARSE = 9
        const val INTERNAL = 10
    }

    val isCancelled: Boolean get() = status == Status.CANCELLED
}
