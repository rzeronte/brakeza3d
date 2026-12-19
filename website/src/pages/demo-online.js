import React, {useRef, useState} from 'react';
import Layout from '@theme/Layout';
import styles from './demo-online.module.css';

// The engine itself, compiled to WebAssembly (Emscripten + WebGL 2). The files live in static/demo and are not
// versioned: build the web target and run `cmake --build build-web --target web_publish` before deploying.
const DEMO_URL = '/demo/index.html';

export default function DemoOnline() {
    const [started, setStarted] = useState(false);
    const playerRef = useRef(null);
    const launch = () => {
        setStarted(true);
        // The player is as tall as the window: bring it right under the navigation bar
        playerRef.current?.scrollIntoView({behavior: 'smooth', block: 'start'});
    };

    return (
        <Layout
            title="Online demo: Brakeza3D running in your browser"
            description="The Brakeza3D engine compiled to WebAssembly: try the editor in your browser, with nothing to install.">
            <main className={styles.mainContent}>
                <div className="container">
                    <h1>Online demo</h1>
                    <p className={styles.description}>
                        The real engine, compiled to WebAssembly and running on WebGL 2 in your browser. It starts
                        empty, with the editor open: add objects and lights, or open one of the example projects
                        from the file browser on the right.
                    </p>
                    <div className={styles.limited}>
                        <b>This is a limited version of the engine.</b> The browser build has no compute shaders
                        and no threads: everything runs on a single thread, GPU particles run on the CPU, and there
                        is no video playback, so it is slower than the desktop build and some scenes take longer to
                        load. For the full engine, get the desktop version from the <a href="/downloads">Downloads</a> page.
                    </div>
                </div>

                <div className={styles.player} ref={playerRef}>
                    {started ? (
                        <iframe
                            className={styles.frame}
                            src={DEMO_URL}
                            title="Brakeza3D online demo"
                            allow="fullscreen; autoplay"
                            allowFullScreen
                        />
                    ) : (
                        <button type="button" className={styles.launch} onClick={launch}>
                            <span className={styles.play}>▶</span>
                            <span>Launch the demo</span>
                            <span className={styles.size}>About 55 MB download</span>
                        </button>
                    )}
                </div>

                <div className="container">
                    <div className={styles.links}>
                        <a className="button button--secondary" href={DEMO_URL} target="_blank" rel="noopener noreferrer">
                            Open in a new tab
                        </a>
                    </div>

                    <ul className={styles.notes}>
                        <li>Works best in a recent Chrome, Edge or Firefox on a desktop computer. WebGL 2 is required.</li>
                        <li>Click inside the engine to give it the keyboard.</li>
                    </ul>
                </div>
            </main>
        </Layout>
    );
}
