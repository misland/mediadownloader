<#
.SYNOPSIS
    从方形 PNG 源图生成 Windows 多尺寸 app.ico（16-256 像素，透明圆角）。

.DESCRIPTION
    - 从画面四边向内做容差泛洪，仅把与边框连通的浅色背景判为透明，保留图标内部的白色箭头。
    - 按不透明区域裁切并居中补成正方形，保留少量留白。
    - 逐尺寸高质量降采样后写入单一 .ico：16-128 使用 BMP 条目，256 使用 PNG 条目。

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\scripts\make_app_icon.ps1 `
        -Source assets\app-icon-source.png -Destination resources\icons\app.ico
#>
param(
    [Parameter(Mandatory = $true)][string]$Source,
    [Parameter(Mandatory = $true)][string]$Destination,
    [int]$Padding = 6,
    [int]$Tolerance = 34
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$code = @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;

public static class IconForge
{
    // 从边框泛洪，把与外部连通的浅色像素标记为透明
    static byte[] BuildAlpha(Bitmap source, int tolerance)
    {
        int w = source.Width, h = source.Height;
        var rect = new Rectangle(0, 0, w, h);
        var data = source.LockBits(rect, ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        int stride = data.Stride;
        var pixels = new byte[stride * h];
        System.Runtime.InteropServices.Marshal.Copy(data.Scan0, pixels, 0, pixels.Length);
        source.UnlockBits(data);

        var alpha = new byte[w * h];
        var visited = new bool[w * h];
        var queue = new Queue<int>();

        // 以四角平均值作为背景基准色
        int bgSumR = 0, bgSumG = 0, bgSumB = 0;
        int[] corners = { 0, (w - 1), (h - 1) * w, (h - 1) * w + (w - 1) };
        foreach (int index in corners)
        {
            int offset = (index / w) * stride + (index % w) * 4;
            bgSumB += pixels[offset]; bgSumG += pixels[offset + 1]; bgSumR += pixels[offset + 2];
        }
        int bgR = bgSumR / 4, bgG = bgSumG / 4, bgB = bgSumB / 4;

        Func<int, int, bool> isBackground = (x, y) =>
        {
            int offset = y * stride + x * 4;
            int b = pixels[offset], g = pixels[offset + 1], r = pixels[offset + 2];
            int distance = Math.Abs(r - bgR) + Math.Abs(g - bgG) + Math.Abs(b - bgB);
            int span = Math.Max(r, Math.Max(g, b)) - Math.Min(r, Math.Min(g, b));
            return distance <= tolerance * 3 && span <= 46;
        };

        Action<int, int> push = (x, y) =>
        {
            int index = y * w + x;
            if (!visited[index] && isBackground(x, y))
            {
                visited[index] = true;
                queue.Enqueue(index);
            }
        };

        for (int x = 0; x < w; x++) { push(x, 0); push(x, h - 1); }
        for (int y = 0; y < h; y++) { push(0, y); push(w - 1, y); }

        while (queue.Count > 0)
        {
            int index = queue.Dequeue();
            int y = index / w, x = index % w;
            if (x > 0) push(x - 1, y);
            if (x + 1 < w) push(x + 1, y);
            if (y > 0) push(x, y - 1);
            if (y + 1 < h) push(x, y + 1);
        }

        for (int index = 0; index < alpha.Length; index++)
        {
            alpha[index] = visited[index] ? (byte)0 : (byte)255;
        }
        return alpha;
    }

    public static Bitmap Prepare(string path, int paddingPercent, int tolerance)
    {
        using (var loaded = new Bitmap(path))
        {
            var source = new Bitmap(loaded.Width, loaded.Height, PixelFormat.Format32bppArgb);
            using (var graphics = Graphics.FromImage(source))
            {
                graphics.DrawImage(loaded, 0, 0, loaded.Width, loaded.Height);
            }

            int w = source.Width, h = source.Height;
            var alpha = BuildAlpha(source, tolerance);

            int minX = w, minY = h, maxX = -1, maxY = -1;
            for (int y = 0; y < h; y++)
            {
                for (int x = 0; x < w; x++)
                {
                    if (alpha[y * w + x] == 0) continue;
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
            if (maxX < 0) throw new InvalidOperationException("未能在源图中识别出图标主体。");

            int bodyW = maxX - minX + 1, bodyH = maxY - minY + 1;
            int side = Math.Max(bodyW, bodyH);
            int pad = Math.Max(2, side * paddingPercent / 100);
            int canvas = side + pad * 2;
            int offsetX = (canvas - bodyW) / 2, offsetY = (canvas - bodyH) / 2;

            var squared = new Bitmap(canvas, canvas, PixelFormat.Format32bppArgb);
            var squaredData = squared.LockBits(new Rectangle(0, 0, canvas, canvas),
                ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            var output = new byte[squaredData.Stride * canvas];

            var sourceData = source.LockBits(new Rectangle(0, 0, w, h),
                ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            var input = new byte[sourceData.Stride * h];
            System.Runtime.InteropServices.Marshal.Copy(sourceData.Scan0, input, 0, input.Length);
            source.UnlockBits(sourceData);

            for (int y = 0; y < bodyH; y++)
            {
                int targetY = y + offsetY;
                for (int x = 0; x < bodyW; x++)
                {
                    int sourceIndex = (y + minY) * w + (x + minX);
                    if (alpha[sourceIndex] == 0) continue;
                    int inOffset = (y + minY) * sourceData.Stride + (x + minX) * 4;
                    int outOffset = targetY * squaredData.Stride + (x + offsetX) * 4;
                    byte a = 255;
                    // 预乘：避免双线性缩放时出现深色描边
                    output[outOffset] = (byte)(input[inOffset] * a / 255);
                    output[outOffset + 1] = (byte)(input[inOffset + 1] * a / 255);
                    output[outOffset + 2] = (byte)(input[inOffset + 2] * a / 255);
                    output[outOffset + 3] = a;
                }
            }

            System.Runtime.InteropServices.Marshal.Copy(output, 0, squaredData.Scan0, output.Length);
            squared.UnlockBits(squaredData);
            return squared;
        }
    }

    // 预乘画布缩放到目标尺寸，返回直通 alpha 的 32 位 BGRA 像素
    public static byte[] Resize(Bitmap premultiplied, int size)
    {
        using (var target = new Bitmap(size, size, PixelFormat.Format32bppPArgb))
        {
            using (var graphics = Graphics.FromImage(target))
            {
                graphics.InterpolationMode = InterpolationMode.HighQualityBicubic;
                graphics.PixelOffsetMode = PixelOffsetMode.HighQuality;
                graphics.CompositingQuality = CompositingQuality.HighQuality;
                graphics.DrawImage(premultiplied, new Rectangle(0, 0, size, size));
            }

            var data = target.LockBits(new Rectangle(0, 0, size, size),
                ImageLockMode.ReadOnly, PixelFormat.Format32bppPArgb);
            var pixels = new byte[data.Stride * size];
            System.Runtime.InteropServices.Marshal.Copy(data.Scan0, pixels, 0, pixels.Length);
            target.UnlockBits(data);

            var result = new byte[size * size * 4];
            for (int index = 0; index < size * size; index++)
            {
                int offset = (index / size) * data.Stride + (index % size) * 4;
                byte b = pixels[offset], g = pixels[offset + 1], r = pixels[offset + 2], a = pixels[offset + 3];
                if (a == 0) continue;
                result[index * 4] = (byte)Math.Min(255, b * 255 / a);
                result[index * 4 + 1] = (byte)Math.Min(255, g * 255 / a);
                result[index * 4 + 2] = (byte)Math.Min(255, r * 255 / a);
                result[index * 4 + 3] = a;
            }
            return result;
        }
    }

    // 32 位 BGRA -> ICO 中的 BMP 条目（含 AND 掩码）
    static byte[] BmpEntry(byte[] bgra, int size)
    {
        int maskStride = ((size + 31) / 32) * 4;
        var buffer = new MemoryStream();
        var writer = new BinaryWriter(buffer);
        writer.Write(40);                 // biSize
        writer.Write(size);               // biWidth
        writer.Write(size * 2);           // biHeight（XOR + AND）
        writer.Write((short)1);           // biPlanes
        writer.Write((short)32);          // biBitCount
        writer.Write(0);                  // BI_RGB
        writer.Write(size * size * 4 + maskStride * size);
        writer.Write(0); writer.Write(0); writer.Write(0); writer.Write(0);
        for (int y = size - 1; y >= 0; y--)   // 自下而上
        {
            for (int x = 0; x < size; x++)
            {
                int offset = (y * size + x) * 4;
                writer.Write(bgra[offset]);
                writer.Write(bgra[offset + 1]);
                writer.Write(bgra[offset + 2]);
                writer.Write(bgra[offset + 3]);
            }
        }
        for (int y = size - 1; y >= 0; y--)
        {
            var row = new byte[maskStride];
            for (int x = 0; x < size; x++)
            {
                if (bgra[(y * size + x) * 4 + 3] == 0) row[x / 8] |= (byte)(0x80 >> (x % 8));
            }
            writer.Write(row);
        }
        writer.Flush();
        return buffer.ToArray();
    }

    static byte[] PngEntry(byte[] bgra, int size)
    {
        using (var bitmap = new Bitmap(size, size, PixelFormat.Format32bppArgb))
        {
            var data = bitmap.LockBits(new Rectangle(0, 0, size, size),
                ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            var strideBuffer = new byte[data.Stride * size];
            for (int y = 0; y < size; y++)
            {
                Array.Copy(bgra, y * size * 4, strideBuffer, y * data.Stride, size * 4);
            }
            System.Runtime.InteropServices.Marshal.Copy(strideBuffer, 0, data.Scan0, strideBuffer.Length);
            bitmap.UnlockBits(data);

            var buffer = new MemoryStream();
            bitmap.Save(buffer, ImageFormat.Png);
            return buffer.ToArray();
        }
    }

    public static void Write(string sourcePath, string destinationPath, int paddingPercent, int tolerance)
    {
        using (var prepared = Prepare(sourcePath, paddingPercent, tolerance))
        {
            int[] sizes = { 16, 24, 32, 48, 64, 128, 256 };
            var payloads = new List<Tuple<int, byte[]>>();
            foreach (int size in sizes)
            {
                var pixels = Resize(prepared, size);
                var data = (size >= 256) ? PngEntry(pixels, size) : BmpEntry(pixels, size);
                payloads.Add(Tuple.Create(size, data));
            }

            var stream = new MemoryStream();
            var writer = new BinaryWriter(stream);
            writer.Write((short)0);   // reserved
            writer.Write((short)1);   // type: icon
            writer.Write((short)payloads.Count);

            int offset = 6 + 16 * payloads.Count;
            foreach (var payload in payloads)
            {
                int size = payload.Item1;
                byte[] data = payload.Item2;
                writer.Write((byte)(size >= 256 ? 0 : size));
                writer.Write((byte)(size >= 256 ? 0 : size));
                writer.Write((byte)0);      // 调色板
                writer.Write((byte)0);      // reserved
                writer.Write((short)1);     // planes
                writer.Write((short)32);    // bit count
                writer.Write(data.Length);
                writer.Write(offset);
                offset += data.Length;
            }
            foreach (var payload in payloads)
            {
                writer.Write(payload.Item2);
            }
            writer.Flush();

            Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(destinationPath)));
            File.WriteAllBytes(destinationPath, stream.ToArray());
        }
    }
}
'@

if (-not ('IconForge' -as [type])) {
    Add-Type -TypeDefinition $code -ReferencedAssemblies System.Drawing
}

$resolvedSource = (Resolve-Path -LiteralPath $Source).Path
[IconForge]::Write($resolvedSource, $Destination, $Padding, $Tolerance)
Write-Output ("已生成：{0}（{1} 字节）" -f $Destination, (Get-Item -LiteralPath $Destination).Length)
