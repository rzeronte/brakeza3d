import React from 'react';
import clsx from 'clsx';
import Link from '@docusaurus/Link';
import useDocusaurusContext from '@docusaurus/useDocusaurusContext';
import Layout from '@theme/Layout';
import styles from './index.module.css';
import useBaseUrl from '@docusaurus/useBaseUrl';

function HomepageHeader() {
    const {siteConfig} = useDocusaurusContext();
    return (
        <header className={clsx('hero hero--primary', styles.heroBanner)}>
            <div className="container">
                <h1 className="hero__title" style={{fontSize: '3.5rem', color: 'white', textShadow: '0 2px 10px rgba(0,0,0,0.3)'}}>
                    Brakeza3D v0.26.12 <br/>Released!
                </h1>
                <p className="hero__subtitle" style={{fontSize: '1.5rem', color: 'rgba(255, 255, 255, 0.95)', textShadow: '0 1px 5px rgba(0,0,0,0.2)'}}>
                    A powerful 2D/3D game engine for indie developers
                </p>
                <div className={styles.buttons} style={{marginTop: '2rem'}}>
                    <Link
                        className="button button--secondary button--lg"
                        to="/docs/getting-started/intro"
                        style={{color: 'white'}}>
                        📖 Get started
                    </Link>
                    <Link
                        className="button button--secondary button--lg"
                        to="/downloads"
                        style={{color: 'white'}}>
                        ⬇️ Downloads
                    </Link>
                    <Link
                        className="button button--secondary button--lg"
                        to="/gallery"
                        style={{color: 'white'}}>
                        🎨 Show me more
                    </Link>
                </div>
            </div>
        </header>
    );
}

function Stats() {
    return (
        <section className={styles.statsSection}>
            <div className="container">
                <div className="row" style={{textAlign: 'center', color: 'var(--ifm-font-color-base)'}}>
                    <div className="col col--3">
                        <h2 className={styles.statsValue}>2D/3D</h2>
                        <p className={styles.statsLabel}>Dual Workflow</p>
                    </div>
                    <div className="col col--3">
                        <h2 className={styles.statsValue}>Extensible</h2>
                        <p className={styles.statsLabel}>Reusable LUA files + Customizable shaders GLSL/Nodes based </p>
                    </div>
                    <div className="col col--3">
                        <h2 className={styles.statsValue}>GUI</h2>
                        <p className={styles.statsLabel}>Intuitive drag & drop, code editor with syntax highlighting</p>
                    </div>
                    <div className="col col--3">
                        <h2 className={styles.statsValue}>AI-Friendly</h2>
                        <p className={styles.statsLabel}>An engine AI can understand, control and build with</p>
                    </div>
                </div>
            </div>
        </section>
    );
}

const NewInRelease = [
    {title: '✨ GPU particles', description: 'Emitters simulated by a compute shader: thousands of particles with no CPU cost.'},
    {title: '🔌 C++ plugins', description: 'Expose your own C++ classes to Lua from a small DLL, without touching the engine.'},
    {title: '📉 Level of detail', description: 'Animation and geometry LOD for crowds, plus a per-script tick rate.'},
    {title: '📦 Build window', description: 'Per-project assets folder and a Build window to package your game from the editor.'},
];

function WhatsNew() {
    return (
        <section className={styles.statsSection} style={{paddingTop: 0}}>
            <div className="container">
                <h2 style={{textAlign: 'center', marginBottom: '1.5rem'}}>New in 0.26.12</h2>
                <div className="row">
                    {NewInRelease.map((item, idx) => (
                        <div key={idx} className="col col--3" style={{marginBottom: '1rem'}}>
                            <div className="card" style={{height: '100%'}}>
                                <div className="card__body">
                                    <h4>{item.title}</h4>
                                    <p>{item.description}</p>
                                </div>
                            </div>
                        </div>
                    ))}
                </div>
                <p style={{textAlign: 'center', marginTop: '1rem'}}>
                    <Link to="/blog/brakeza3d-0-26-12">Read the release post</Link> ·{' '}
                    <Link to="https://github.com/rzeronte/brakeza3d/releases/tag/0.26.12">Release notes on GitHub</Link>
                </p>
            </div>
        </section>
    );
}

const FeatureList = [
    {
        title: '🎮 Game-Ready',
        description: 'Built-in physics, collision detection, particle systems, and lighting. Everything you need to create professional games.',
    },
    {
        title: '📝 Lua Scripting',
        description: 'Write game logic in Lua with full access to the engine API. Fast iteration without recompilation.',
    },
    {
        title: '🎨 Powerful Editor',
        description: 'Integrated scene 2-editor with real-time preview. Drag-and-drop assets, visual debugging, and more.',
    },
    {
        title: '⚡ High Performance',
        description: 'Optimized rendering pipeline with modern OpenGL: instancing, GPU particles and level of detail. GLSL shaders for custom visual effects.',
    },
    {
        title: '🔧 Cross-Platform',
        description: 'Build once, deploy to multiple platforms. Windows, Linux, and more with consistent behavior.',
    },
    {
        title: '📚 Well Documented',
        description: 'Comprehensive documentation, tutorials, and examples to get you started quickly.',
    },
    {
        title: '🔓 Open Source',
        description: 'GPLv3 and built on C++ / SDL / Bullet / OpenGL / GLM / Assimp / Lua.',
    },
];

function Feature({title, description}) {
    return (
        <div className={clsx('col col--4')} style={{marginBottom: '2rem'}}>
            <div className="card" style={{height: '100%'}}>
                <div className="card__body">
                    <h3>{title}</h3>
                    <p>{description}</p>
                </div>
            </div>
        </div>
    );
}

function VideoSection() {
    return (
        <section className={styles.videoSection}>
            <div className="container">
                <div className={styles.videoGrid}>
                    <div className={styles.videoWrapper}>
                        <iframe
                            src="https://www.youtube.com/embed/_719nP1fJsY"
                            title="Brakeza3D game engine demo video 1"
                            frameBorder="0"
                            allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture"
                            allowFullScreen
                        ></iframe>
                    </div>
                    <div className={styles.videoWrapper}>
                        <iframe
                            src="https://www.youtube.com/embed/VtCWW-WrppE"
                            title="Brakeza3D game engine demo video 2"
                            frameBorder="0"
                            allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture"
                            allowFullScreen
                        ></iframe>
                    </div>
                    <div className={styles.videoWrapper}>
                        <iframe
                            src="https://www.youtube.com/embed/jVw86U4L6mo"
                            title="Project DarkHeaZ trailer, built in Lua with Brakeza3D"
                            frameBorder="0"
                            allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture"
                            allowFullScreen
                        ></iframe>
                    </div>
                </div>
                <p style={{textAlign: 'center', marginTop: '1rem'}}>
                    <Link to="/videos/candelabra-gameplay-preview">Candelabra gameplay preview</Link> ·{' '}
                    <Link to="/videos/candelabra-in-game-trailer">Candelabra in-game trailer</Link> ·{' '}
                    <Link to="/videos/candelabra-preview">Candelabra preview</Link> ·{' '}
                    <Link to="/videos/engine-demo-tour">Full engine demo tour</Link> ·{' '}
                    <Link to="/videos/darkheaz-trailer">Project DarkHeaZ trailer</Link> ·{' '}
                    <Link to="/videos">All videos</Link>
                </p>
            </div>
        </section>
    );
}

function HomepageFeatures() {
    return (
        <section className={styles.featuresSection}>
            <div className="container">
                <div className="row">
                    {FeatureList.map((props, idx) => (
                        <Feature key={idx} {...props} />
                    ))}
                </div>
            </div>
        </section>
    );
}

function ProjectShowcase() {
    const projects = [
        {image: 'img/gallery/01.png', title: 'Show case 1'},
        {image: 'img/gallery/02.png', title: 'Show case 2'},
        {image: 'img/gallery/03.png', title: 'Show case 3'},
        {image: 'img/gallery/04.png', title: 'Show case 4'},
        {image: 'img/gallery/05.png', title: 'Show case 5'},
        {image: 'img/gallery/14.png', title: 'Show case 6'},
        {image: 'img/gallery/15.png', title: 'Show case 7'},
        {image: 'img/gallery/16.png', title: 'Show case 8'},
        {image: 'img/gallery/17.png', title: 'Show case 9'},
    ];

    return (
        <section className={styles.showcaseSection}>
            <div className="container">
                <div className="row">
                    {projects.map((project, idx) => (
                        <div key={idx} className="col col--4">
                            <div className="card">
                                <div className="card__image">
                                    <img
                                        src={useBaseUrl(project.image)}
                                        alt={`${project.title}: game made with the Brakeza3D engine`}
                                        style={{width: '100%'}}
                                    />
                                </div>
                                <div className="card__body">
                                    <h4>{project.title}</h4>
                                </div>
                            </div>
                        </div>
                    ))}
                </div>

                <div style={{textAlign: 'center', marginTop: '2rem'}}>
                    <Link className="button button--secondary button--lg" to="/gallery">
                        View Full Gallery →
                    </Link>
                </div>
            </div>
        </section>
    );
}

function FinalCTA() {
    return (
        <section className={styles.ctaSection}>
            <div className="container">
                <h2 style={{fontSize: '2.5rem', marginBottom: '1rem', color: 'white', textShadow: '0 2px 10px rgba(0,0,0,0.3)'}}>
                    Ready to Start Creating?
                </h2>
                <p style={{fontSize: '1.3rem', marginBottom: '2rem', color: 'rgba(255, 255, 255, 0.95)', textShadow: '0 1px 5px rgba(0,0,0,0.2)'}}>
                    Join developers worldwide building amazing games with Brakeza3D
                </p>
                <div className={styles.buttons}>
                    <Link
                        className="button button--secondary button--lg"
                        to="/docs/getting-started/intro"
                        style={{color: 'white'}}>
                        📖 Get started
                    </Link>
                    <Link
                        className="button button--secondary button--lg"
                        to="/downloads"
                        style={{color: 'white'}}>
                        ⬇️ Downloads
                    </Link>
                    <Link
                        className="button button--secondary button--lg"
                        to="/gallery"
                        style={{color: 'white'}}>
                        🎨 Show me more
                    </Link>
                </div>
            </div>
        </section>
    );
}

export default function Home() {
    const {siteConfig} = useDocusaurusContext();
    return (
        <Layout
            title="Brakeza3D: Open Source 2D/3D Game Engine with Lua Scripting"
            description="Brakeza3D is a free, open source C++ game engine for 2D and 3D games: deferred OpenGL rendering, Lua scripting, Bullet physics, GLSL and node-based shaders, and an integrated editor. Windows and Linux.">
            <HomepageHeader />
            <main>
                <Stats />
                <WhatsNew />
                <VideoSection />
                <ProjectShowcase />
                <HomepageFeatures />
            </main>
            <FinalCTA />
        </Layout>
    );
}
