/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 */

#import "config.h"

#if ENABLE(MODEL_PROCESS)

#import "WKModelProcessModelLayer.h"

#import "ModelProcessModelPlayerProxy.h"
#import <wtf/RefPtr.h>

@implementation WKModelProcessModelLayer {
    ThreadSafeWeakPtr<WebKit::ModelProcessModelPlayerProxy> _player;
}

- (void)setPlayer:(ThreadSafeWeakPtr<WebKit::ModelProcessModelPlayerProxy>)player
{
    _player = player;
}

- (ThreadSafeWeakPtr<WebKit::ModelProcessModelPlayerProxy>)player
{
    return _player;
}

- (void)setOpacity:(float)opacity
{
    [super setOpacity:opacity];

    if (RefPtr strongPlayer = _player.get())
        strongPlayer->updateOpacity();
}

- (void)layoutSublayers
{
    [super layoutSublayers];

    if (RefPtr strongPlayer = _player.get())
        strongPlayer->updateTransformAfterLayout();
}

@end

#endif // MODEL_PROCESS
