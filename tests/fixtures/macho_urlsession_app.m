// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)alloc;
+ (instancetype)new;
@end
@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
- (instancetype)initWithData:(id)data encoding:(unsigned long)encoding;
- (signed char)isEqualToString:(NSString*)other;
@end
@interface NSURL : NSObject
+ (instancetype)URLWithString:(NSString*)string;
@end
@interface NSURLRequest : NSObject
+ (instancetype)requestWithURL:(NSURL*)url;
@end
@interface NSData : NSObject
+ (instancetype)dataWithContentsOfURL:(NSURL*)url;
@end
@interface NSFileManager : NSObject
+ (instancetype)defaultManager;
- (signed char)removeItemAtURL:(NSURL*)url error:(id*)error;
@end
@interface NSDate : NSObject
+ (instancetype)dateWithTimeIntervalSinceNow:(double)seconds;
@end
@interface NSRunLoop : NSObject
+ (instancetype)currentRunLoop;
- (void)runUntilDate:(NSDate*)date;
@end
@interface NSThread : NSObject
+ (signed char)isMainThread;
@end
@interface NSOperationQueue : NSObject
+ (instancetype)mainQueue;
@end
@interface NSError : NSObject
- (long)code;
- (NSString*)domain;
@end
@interface NSHTTPURLResponse : NSObject
- (long)statusCode;
@end
@interface NSURLSessionConfiguration : NSObject
+ (instancetype)defaultSessionConfiguration;
- (void)setTimeoutIntervalForResource:(double)seconds;
@end
@interface NSURLSessionDownloadTask : NSObject
- (NSHTTPURLResponse*)response;
- (void)resume;
- (void)cancel;
@end
@interface NSURLSession : NSObject
+ (instancetype)sessionWithConfiguration:(NSURLSessionConfiguration*)configuration
                                delegate:(id)delegate
                           delegateQueue:(NSOperationQueue*)queue;
- (NSURLSessionDownloadTask*)downloadTaskWithRequest:(NSURLRequest*)request;
- (void)finishTasksAndInvalidate;
@end
extern void NSLog(NSString* format, ...);

@interface DownloadDelegate : NSObject
@property(nonatomic, weak) NSURLSession* session;
@property(nonatomic, weak) NSURLSessionDownloadTask* task;
@property(nonatomic, strong) NSString* body;
@property(nonatomic, strong) NSError* error;
@property(nonatomic) long status;
@property(nonatomic) int downloads;
@property(nonatomic) int completions;
@property(nonatomic) int invalidations;
@property(nonatomic) int badCallback;
@property(nonatomic) int cancelOnProgress;
@end

@implementation DownloadDelegate
- (void)verifySession:(NSURLSession*)session task:(NSURLSessionDownloadTask*)task
{
    if (session != self.session || task != self.task || ![NSThread isMainThread])
    {
        self.badCallback = 1;
        NSLog(@"Unexpected download callback: session match %d, task match %d, main thread %d",
              session == self.session, task == self.task, [NSThread isMainThread]);
    }
}
- (void)URLSession:(NSURLSession*)session
                 downloadTask:(NSURLSessionDownloadTask*)task
    didFinishDownloadingToURL:(NSURL*)url
{
    [self verifySession:session task:task];
    self.downloads += 1;
    self.status = [task.response statusCode];
    self.body = [[NSString alloc] initWithData:[NSData dataWithContentsOfURL:url] encoding:4];
    if (self.completions || ![[NSFileManager defaultManager] removeItemAtURL:url error:0])
    {
        self.badCallback = 1;
        NSLog(@"Unexpected download location %@ or callback order", url);
    }
}
- (void)URLSession:(NSURLSession*)session
                 downloadTask:(NSURLSessionDownloadTask*)task
                 didWriteData:(long long)written
            totalBytesWritten:(long long)total
    totalBytesExpectedToWrite:(long long)expected
{
    [self verifySession:session task:task];
    if (self.cancelOnProgress && written > 0 && total >= written && expected > total)
    {
        self.cancelOnProgress = 0;
        [task cancel];
    }
}
- (void)URLSession:(NSURLSession*)session
                    task:(NSURLSessionDownloadTask*)task
    didCompleteWithError:(NSError*)error
{
    [self verifySession:session task:task];
    self.completions += 1;
    self.error = error;
}
- (void)URLSession:(NSURLSession*)session didBecomeInvalidWithError:(NSError*)error
{
    if (session != self.session || error || ![NSThread isMainThread])
    {
        self.badCallback = 1;
    }
    self.invalidations += 1;
}
@end

static void step_run_loop(void)
{
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
}

static int download(const char* url, NSString* body, long status, long expected_error)
{
    DownloadDelegate* delegate = [DownloadDelegate new];
    NSURLSessionConfiguration* config = [NSURLSessionConfiguration defaultSessionConfiguration];
    [config setTimeoutIntervalForResource:5];
    NSURLSession* session = [NSURLSession sessionWithConfiguration:config
                                                          delegate:delegate
                                                     delegateQueue:[NSOperationQueue mainQueue]];
    NSURLRequest* request =
        [NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithUTF8String:url]]];
    NSURLSessionDownloadTask* task = [session downloadTaskWithRequest:request];
    if (!session || !task)
    {
        return 1;
    }
    delegate.session = session;
    delegate.task = task;
    delegate.cancelOnProgress = expected_error == -999;
    [task resume];
    if (expected_error == -999)
    {
        [session finishTasksAndInvalidate];
    }
    for (unsigned i = 0; !delegate.completions && i < 300; ++i)
    {
        step_run_loop();
    }
    if (delegate.completions != 1 || delegate.badCallback)
    {
        NSLog(@"%@ completed %d times; downloads %d; error %@", request, delegate.completions,
              delegate.downloads, delegate.error);
        return 2;
    }
    if (body)
    {
        if (delegate.downloads != 1 || delegate.status != status || delegate.error ||
            ![delegate.body isEqualToString:body])
        {
            NSLog(@"%@ status %ld; downloads %d; body %@; error %@", request, delegate.status,
                  delegate.downloads, delegate.body, delegate.error);
            return 3;
        }
    }
    else if (delegate.downloads || !delegate.error ||
             ![delegate.error.domain isEqualToString:@"NSURLErrorDomain"] ||
             delegate.cancelOnProgress || delegate.error.code != expected_error)
    {
        NSLog(@"%@ downloads %d; error %@", request, delegate.downloads, delegate.error);
        return 4;
    }

    if (expected_error != -999)
    {
        [session finishTasksAndInvalidate];
    }
    for (unsigned i = 0; !delegate.invalidations && i < 50; ++i)
    {
        step_run_loop();
    }
    if (delegate.invalidations != 1 || delegate.badCallback)
    {
        NSLog(@"%@ did not invalidate cleanly", request);
        return 5;
    }
    return 0;
}

int main(int argc, const char* argv[])
{
    if (argc != 8)
    {
        return 1;
    }
    const int success = download(argv[1], @"release notes\n", 200, 0);
    if (success)
    {
        return 10 + success;
    }
    const int missing = download(argv[2], @"not found\n", 404, 0);
    if (missing)
    {
        return 20 + missing;
    }
    const int truncated = download(argv[3], 0, 0, -1005);
    if (truncated)
    {
        return 30 + truncated;
    }
    const int canceled = download(argv[4], 0, 0, -999);
    if (canceled)
    {
        return 40 + canceled;
    }
    const int empty = download(argv[5], @"", 200, 0);
    if (empty)
    {
        return 50 + empty;
    }
    const int loop = download(argv[6], 0, 0, -1007);
    if (loop)
    {
        return 60 + loop;
    }
    const int file = download(argv[7], 0, 0, -1002);
    return file ? 70 + file : 0;
}
