import React, {useState} from 'react';
import Layout from '@theme/Layout';
import styles from './demo-online.module.css';

// The engine itself, compiled to WebAssembly (Emscripten + WebGL 2). The files live in static/demo and are not
// versioned: build the web target and run `cmake --build build-web --target web_publish` before deploying.
const DEMO_URL = '/demo/index.html';

export default function DemoOnline() {
    const [started, setStarted] = useState(false);

    return (
        <Layout
            title="Online demo: Brakeza3D running in your browser"
            description="The Brakeza3D engine compiled to WebAssembly: play the tutorial demos (lighting, shaders, particles, physics, animation) in your browser, with nothing to install.">
            <main className={styles.mainContent}>
                <div className="container">
                    <h1>Online demo</h1>
                    <p className={styles.description}>
                        This is the real engine, compiled to WebAssembly and running on WebGL 2 in your browser.
                        It starts empty, with the editor open: add objects and lights, or open one of the example
                        projects from the file browser on the right.
                    </p>

                    <div className={styles.player}>
                        {started ? (
                            <iframe
                                className={styles.frame}
                                src={DEMO_URL}
                                title="Brakeza3D online demo"
                                allow="fullscreen; autoplay"
                                allowFullScreen
                            />
                        ) : (
                            <button type="button" className={styles.launch} onClick={() => setStarted(true)}>
                                <span className={styles.play}>▶</span>
                                <span>Launch the demo</span>
                                <span className={styles.size}>About 55 MB download</span>
                            </button>
                        )}
                    </div>

                    <div className={styles.links}>
                        <a className="button button--secondary" href={DEMO_URL} target="_blank" rel="noopener noreferrer">
                            Open in a new tab
                        </a>
                    </div>

                    <ul className={styles.notes}>
                        <li>Works best in a recent Chrome, Edge or Firefox on a desktop computer. WebGL 2 is required.</li>
                        <li>Click inside the engine to give it the keyboard.</li>
                        <li>
                            The web build runs on a single thread and has no compute shaders or video playback, so
                            some scenes take longer to load and GPU particles fall back to the CPU. The desktop
                            build, from the <a href="/downloads">Downloads</a> page, has all of it.
                        </li>
                    </ul>
                </div>
            </main>
        </Layout>
    );
}
