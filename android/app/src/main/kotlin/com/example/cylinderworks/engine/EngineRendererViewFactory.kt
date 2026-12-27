package com.example.cylinderworks.engine

import android.content.Context
import androidx.lifecycle.Lifecycle
import io.flutter.plugin.platform.PlatformView
import io.flutter.plugin.platform.PlatformViewFactory
import io.flutter.plugin.common.StandardMessageCodec

class EngineRendererViewFactory(private val lifecycle: Lifecycle) : PlatformViewFactory(StandardMessageCodec.INSTANCE) {
    override fun create(context: Context?, viewId: Int, args: Any?): PlatformView {
        requireNotNull(context) { "Context must not be null" }
        return EngineRendererView(context, lifecycle)
    }
}
