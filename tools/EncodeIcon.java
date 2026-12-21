import java.io.File;
import javax.imageio.*;
import javax.imageio.metadata.IIOMetadataNode;
import javax.imageio.plugins.jpeg.JPEGImageWriteParam;

// Encode the supplied 256px RGB artwork using the same JFIF profile as libnx.
class EncodeIcon {
    public static void main(String[] args) throws Exception {
        var image = ImageIO.read(new File(args[0]));
        if (image.getWidth()!=256 || image.getHeight()!=256 || image.getColorModel().hasAlpha())
            throw new IllegalArgumentException("Expected a 256x256 RGB input");
        var writer = ImageIO.getImageWritersByFormatName("JPEG").next();
        try (var out=ImageIO.createImageOutputStream(new File(args[1]))) {
            writer.setOutput(out);
            var p = (JPEGImageWriteParam)writer.getDefaultWriteParam();
            p.setCompressionMode(ImageWriteParam.MODE_EXPLICIT);
            p.setCompressionQuality(0.92f);
            p.setProgressiveMode(ImageWriteParam.MODE_DISABLED);
            p.setOptimizeHuffmanTables(true);
            var m=writer.getDefaultImageMetadata(ImageTypeSpecifier.createFromRenderedImage(image),p);
            var format=m.getNativeMetadataFormatName();
            var root=(IIOMetadataNode)m.getAsTree(format);
            ((IIOMetadataNode)root.getElementsByTagName("app0JFIF").item(0)).setAttribute("minorVersion","1");
            var components=root.getElementsByTagName("componentSpec");
            for (int i=0; i<components.getLength(); i++) {
                var c=(IIOMetadataNode)components.item(i);
                c.setAttribute("HsamplingFactor","1");
                c.setAttribute("VsamplingFactor","1");
            }
            m.setFromTree(format,root);
            writer.write(null,new IIOImage(image,null,m),p);
        } finally {
            writer.dispose();
        }
    }
}
