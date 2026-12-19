import React from 'react';
import Layout from '@theme/Layout';
import styles from './demo-online.module.css';

// The engine itself, compiled to WebAssembly (Emscripten + WebGL 2). The files live in static/demo and are not
// versioned: build the web target and run `cmake --build build-web --target web_publish` before deploying.
const DEMO_URL = '/demo/index.html';

export default function DemoOnline() {
    return (
        <Layout
            title="Online demo: Brakeza3D running in your browser"
            description="The Brakeza3D engine compiled to WebAssembly: try the editor in your browser, with nothing to install.">
            <main className={styles.mainContent}>
                <div className="container">
                    <h1>Online demo</h1>
                    <div className={styles.limited}>
                        <b>This is a limited version of the engine.</b> The browser build has no compute shaders
                        and no threads: everything runs on a single thread, GPU particles run on the CPU, and there
                        is no video playback, so it is slower than the desktop build and some scenes take longer to
                        load. For the full engine, get the desktop version from the <a href="/downloads">Downloads</a> page. To build the web version yourself, see <a href="/docs/advanced/web-build">Web build (WebAssembly)</a>.
                    </div>
                    <a className="button button--primary button--lg" href={DEMO_URL} target="_blank" rel="noopener noreferrer">
                        Open in a new tab
                    </a>
                </div>
            </main>
        </Layout>
    );
}
