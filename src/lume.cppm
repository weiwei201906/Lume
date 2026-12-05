// Lume public module root.
//
// Consumers import this module. The root re-exports the stable public surface;
// internal modules stay importable but are not part of the compatibility
// contract.
export module lume;

export import lume.core;
export import lume.config;
export import lume.foundation;
export import lume.render;
export import lume.layout;
export import lume.text;
export import lume.widget.defaults;
export import lume.animation;
export import lume.gesture;
export import lume.engine;
export import lume.embedder;
export import lume.app;
