import React from 'react';
import Layout from '@theme/Layout';
import styles from './demo-online.module.css';

// The engine itself, compiled to WebAssembly (Emscripten + WebGL 2). The files live in static/demo and are not
// versioned: build the web target and run `cmake --build build-web --target web_publish` before deploying.
const DEMO_URL = '/demo/index.html';
// The tutorial project opens with its demo browser (Demos / Tour buttons at the bottom)
const TUTORIALS_URL = '/demo/index.html?project=TutorialsProject.json';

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
                    <div className={styles.buttons}>
                        <a className="button button--primary button--lg" href={DEMO_URL} target="_blank" rel="noopener noreferrer">
                            Open the engine
                        </a>
                        <a className="button button--secondary button--lg" href={TUTORIALS_URL} target="_blank" rel="noopener noreferrer">
                            Open the tutorial demos
                        </a>
                    </div>
                    <p className={styles.hint}>
                        Both open in a new tab. The first one starts the editor with an empty scene; the second one loads
                        the tutorial project, with a demo browser to jump between the example scenes.
                    </p>
                </div>
            </main>
        </Layout>
    );
}
