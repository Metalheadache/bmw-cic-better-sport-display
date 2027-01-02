/* The isolated worker already has an independent process watchdog.
 * Never start or continue a send after the dashboard lease expires. */
static void hybrid_begin(cicfw_u32 deadline) { (void)deadline; }
static int hybrid_end(int result) { return result; }
static int native_write(Byte *data, unsigned n, cicfw_u32 deadline)
{
    return mt_allowed() ? channel_send(data,n,deadline) : -1;
}
