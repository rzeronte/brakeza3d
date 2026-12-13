import React from 'react';
import VideoWatchPage from '../../components/VideoWatchPage';
import {videos} from '../../data/videos';

export default function CandelabraInGameTrailer() {
    return <VideoWatchPage video={videos.find((v) => v.slug === 'candelabra-in-game-trailer')} />;
}
